#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""USB role control and supervised IPv4LL/DHCP; never used in audio callbacks."""
import fcntl
import hashlib
import ipaddress
import json
import os
from pathlib import Path
import re
import subprocess
import time
import uuid

HELPER_SHA='4d08218968b388b860a43f6c3d770b2b5fb09826a1bf4205d4e1b613e91cc387'
IFACE=re.compile(r'[A-Za-z0-9_.:-]{1,15}')


def atomic(path,value):
    path.parent.mkdir(parents=True,exist_ok=True)
    temporary=path.with_name(path.name+'.new-'+uuid.uuid4().hex)
    try:
        fd=os.open(temporary,os.O_WRONLY|os.O_CREAT|os.O_EXCL|os.O_CLOEXEC,0o600)
        with os.fdopen(fd,'w') as stream:stream.write(json.dumps(value)+'\n')
        temporary.replace(path)
    finally:temporary.unlink(missing_ok=True)


def command(args,timeout=10,**kwargs):
    return subprocess.run([str(x) for x in args],capture_output=True,text=True,timeout=timeout,check=True,**kwargs).stdout


def host_running(root=Path('/')):
    # Absence of a UDC alone is not proof of an operational host controller.
    if list((root/'sys/class/udc').glob('*')):return False
    return any((d/'driver').exists() for d in (root/'sys/bus/platform/devices').glob('*')
               if (d/'driver').is_symlink() and (d/'driver').resolve().name=='xhci-hcd')


def adapters(root=Path('/')):
    result=[]
    for path in sorted((root/'sys/class/net').glob('*')):
        try:
            if not IFACE.fullmatch(path.name):continue
            dev=(path/'device').resolve(strict=True)
            driver=(path/'device/driver').resolve(strict=True).name
            if driver not in ('cdc_ether','cdc_ncm'):continue
            if not any(re.fullmatch(r'usb\d+',part) for part in dev.parts):continue
            move=False
            for parent in (dev,*dev.parents):
                if (parent/'idVendor').is_file():
                    def read(field):
                        try:return (parent/field).read_text().strip().casefold()
                        except OSError:return ''
                    product,manufacturer=read('product'),read('manufacturer')
                    move=bool(re.search(r'\bmove\b',product)) and ('ableton' in product or 'ableton' in manufacturer or read('idVendor')=='2982')
                    break
            # Do not configure arbitrary NCM modems/phone tethering interfaces.
            if driver=='cdc_ncm' and not move:continue
            try:carrier=(path/'carrier').read_text().strip()=='1'
            except OSError:carrier=False  # a DOWN netdev can return EINVAL
            result.append(dict(name=path.name,index=int((path/'ifindex').read_text()),
                               mac=(path/'address').read_text().strip(),carrier=carrier,
                               driver=driver,mode='dhcp' if move else 'ipv4ll',peer='Move' if move else 'USB peer'))
        except (OSError,ValueError):continue
    return result


def ipv4s(name,runner=command):
    text=runner(['/sbin/ip','-4','-o','address','show','dev',name])
    return re.findall(r'\binet\s+(\d+\.\d+\.\d+\.\d+)/',text)


def change_address(name,previous,current,runner,commit):
    """Keep the old kernel address and lease if any transaction step fails."""
    undo=[]
    def args(action,cidr):
        command=['/sbin/ip','address',action,cidr]
        if action=='add':
            value=ipaddress.IPv4Interface(cidr)
            command+=['brd',str(value.network.broadcast_address)]
            if value.ip.is_link_local:command+=['scope','link']
        return command+['dev',name]
    def change(action,cidr):
        runner(args(action,cidr));undo.append(args('del' if action=='add' else 'add',cidr))
    try:
        # The same IP with a changed prefix cannot be added twice on Linux.
        if previous and current and ipaddress.IPv4Interface(previous).ip==ipaddress.IPv4Interface(current).ip:
            change('del',previous);previous=None
        if current:change('add',current)
        if previous:change('del',previous)
        commit()
    except Exception as error:
        failures=[]
        for command in reversed(undo):
            try:runner(command)
            except Exception as recovery:failures.append(str(recovery))
        if failures:raise RuntimeError(str(error)+'; address rollback failed: '+'; '.join(failures)) from error
        raise


def address_event(event,name,address,folder,token,root=Path('/'),runner=command):
    if event not in ('BIND','CONFLICT','UNBIND','STOP') or not IFACE.fullmatch(name):raise ValueError('Invalid IPv4LL event')
    ip=ipaddress.IPv4Address(address)
    if not ipaddress.IPv4Address('169.254.1.0')<=ip<=ipaddress.IPv4Address('169.254.254.255'):raise ValueError('Not a usable IPv4LL address')
    with (folder/'lock').open('a') as lock:
        fcntl.flock(lock,fcntl.LOCK_EX)
        lease=json.loads((folder/'lease').read_text())
        if lease['token']!=token or lease['name']!=name:raise ValueError('Unowned IPv4LL event')
        current=next((x for x in adapters(root) if x['name']==name),None)
        same=current and (current['index'],current['mac'])==(lease['index'],lease['mac'])
        if event=='BIND':
            if not same:raise ValueError('USB interface identity changed')
            if lease.get('address')==str(ip):return
            if lease.get('address'):raise ValueError('Previous lease must be removed first')
            if str(ip) in ipv4s(name,runner):raise ValueError('Address already owned outside this feature')
            change_address(name,None,str(ip)+'/16',runner,lambda:atomic(folder/'lease',dict(lease,address=str(ip))))
        else:
            if lease.get('address')!=str(ip):return
            change_address(name,str(ip)+'/16' if same else None,None,runner,lambda:atomic(folder/'lease',dict(lease,address=None)))


def dhcp_event(event,values,folder,token,root=Path('/'),runner=command):
    if event not in ('bound','renew','deconfig','nak','leasefail'):raise ValueError('Unknown DHCP event')
    name=values.get('interface','')
    if not IFACE.fullmatch(name):raise ValueError('Invalid DHCP interface')
    with (folder/'lock').open('a') as lock:
        fcntl.flock(lock,fcntl.LOCK_EX)
        lease=json.loads((folder/'lease').read_text())
        if lease.get('mode')!='dhcp' or lease['token']!=token or lease['name']!=name:raise ValueError('Unowned DHCP event')
        peer=next((x for x in adapters(root) if x['name']==name),None)
        same=peer and peer.get('mode')=='dhcp' and (peer['index'],peer['mac'])==(lease['index'],lease['mac'])
        if event in ('bound','renew'):
            if not same:raise ValueError('Move USB identity changed')
            address=ipaddress.IPv4Address(values['ip'])
            network=ipaddress.IPv4Network(str(address)+'/'+values['subnet'],strict=False)
            if not 16<=network.prefixlen<=30 or address in (network.network_address,network.broadcast_address) or address.is_multicast or address.is_loopback or address.is_unspecified:
                raise ValueError('Invalid Move DHCP address/netmask')
            cidr=str(address)+'/'+str(network.prefixlen)
            if cidr==lease.get('cidr'):return
            # A USB subnet must not shadow the Wi-Fi path or another interface.
            rows=runner(['/sbin/ip','-4','-o','address','show'])
            for other,cidr_value in re.findall(r'^\d+:\s+(\S+).*?\binet\s+(\d+\.\d+\.\d+\.\d+/\d+)',rows,re.M):
                other=other.split('@',1)[0]
                if other!=name and network.overlaps(ipaddress.IPv4Network(cidr_value,strict=False)):
                    raise ValueError('Move USB subnet overlaps '+other)
            if str(address) in ipv4s(name,runner) and str(address)!=lease.get('address'):
                raise ValueError('DHCP address already owned outside this feature')
            change_address(name,lease.get('cidr'),cidr,runner,
                           lambda:atomic(folder/'lease',dict(lease,address=str(address),cidr=cidr)))
        elif event in ('deconfig','nak'):
            change_address(name,lease.get('cidr') if same else None,None,runner,
                           lambda:atomic(folder/'lease',dict(lease,address=None,cidr=None)))
        # DHCP router/DNS/search-domain options are deliberately never applied.


class Roles:
    def __init__(self,app,root=Path('/'),runner=command):self.app,self.root,self.runner=app,root,runner
    def apply(self,role):
        if role not in ('host','computer'):raise ValueError('Invalid USB role')
        helper=self.root/'opt/launcher/apps/audio-routing/usbmode.sh'
        if not helper.is_file() or hashlib.sha256(helper.read_bytes()).hexdigest()!=HELPER_SHA:
            raise ValueError('Installed USB role helper differs from verified pin; unchanged')
        if role=='host':
            if not (self.app/'host-runtime-v1/avahi-autoipd').is_file():raise ValueError('Private IPv4LL runtime missing')
            if not (self.root/'lib/modules').is_dir():raise ValueError('Kernel module inventory unavailable')
        env=dict(os.environ);env.pop('USBMODE_TEST_DIR',None)
        status=self.runner(['/bin/sh',str(helper),'status'],env=env,timeout=45)
        old=re.search(r'configured=(dwc2|xhci)\b',status)
        if not old:raise ValueError('USB helper did not report configured role')
        previous='host' if old[1]=='xhci' else 'computer'
        try:self.runner(['/bin/sh',str(helper),'set','xhci' if role=='host' else 'dwc2'],env=env,timeout=45)
        except Exception:
            self.runner(['/bin/sh',str(helper),'set',old[1]],env=env,timeout=45)
            raise
        return previous


class Manager:
    def __init__(self,app,run,root=Path('/'),runner=command,popen=subprocess.Popen,data=None):
        self.app,self.run,self.root,self.runner,self.popen=app,run,root,runner,popen
        self.folder=run/'s4-link-usb-host';self.child=None;self.interface='';self.retry=0.;self.module_tried=False
        self.status='Disabled';self.identity=None;self.token=None;self.data=data;self.last_report=None;self.module_errors={}
    def publish(self):
        report=dict(status=self.status,interface=self.interface,host_running=host_running(self.root),module_errors=self.module_errors)
        atomic(self.run/'s4-link.usb-host.json',report)
        if self.data is not None and report!=self.last_report:
            path=self.data/'usb-host-history.json'
            try:
                history=json.loads(path.read_text()) if path.stat().st_size<16384 else []
                if not isinstance(history,list):history=[]
            except (OSError,ValueError):history=[]
            boot=(self.root/'proc/sys/kernel/random/boot_id')
            try:boot_id=boot.read_text().strip()
            except OSError:boot_id='unknown'
            atomic(path,(history+[dict(report,boot_id=boot_id,monotonic_seconds=time.monotonic())])[-16:])
            self.last_report=report
    def close(self):
        if self.child is not None:
            self.child.terminate()
            try:self.child.wait(timeout=3)
            except subprocess.TimeoutExpired:self.child.kill();self.child.wait(timeout=2)
            self.child=None
        if self.token:
            try:
                lease=json.loads((self.folder/'lease').read_text())
                if lease.get('mode')=='dhcp':dhcp_event('deconfig',dict(interface=lease['name']),self.folder,self.token,self.root,self.runner)
                elif lease.get('address'):address_event('STOP',lease['name'],lease['address'],self.folder,self.token,self.root,self.runner)
                (self.folder/'lease').unlink(missing_ok=True)
            except (OSError,ValueError,RuntimeError,subprocess.SubprocessError) as error:
                self.status='USB cleanup pending: '+str(error)
                return False
        self.identity=None;self.token=None;self.interface=''
        return True
    def tick(self,active):
        if not active:
            if not self.close():self.publish();return ''
            self.status='Disabled';self.publish();return ''
        if not host_running(self.root):
            if not self.close():self.publish();return ''
            self.status='Restart required for Host';self.publish();return ''
        if self.token and self.child is None:
            if not self.close():self.publish();return ''
        if not self.module_tried:
            for module in ('cdc_ether','cdc_ncm'):
                try:self.runner(['/sbin/modprobe',module])
                except (OSError,subprocess.SubprocessError) as error:self.module_errors[module]=str(error)
            self.module_tried=True
        devices=adapters(self.root)
        if len(devices)!=1:
            if not self.close():self.publish();return ''
            self.status='None' if not devices else 'Connect only one CDC peer';self.publish();return self.interface
        peer=devices[0];identity=(peer['name'],peer['index'],peer['mac'],peer.get('mode','ipv4ll'))
        if identity!=self.identity:
            if not self.close():self.publish();return ''
            self.identity=identity;self.retry=0.
            self.runner(['/sbin/ip','link','set','dev',peer['name'],'up'])
        self.interface=peer['name']
        if not peer['carrier']:
            if not self.close():self.publish();return ''
            self.status='Waiting for USB carrier';self.publish();return self.interface
        if self.child and self.child.poll() is not None:
            if not self.close():self.publish();return ''
            self.identity=identity;self.retry=time.monotonic()+15
        if not self.child and time.monotonic()>=self.retry:
            # Never take ownership of an interface another IPv4LL client configured.
            existing=ipv4s(peer['name'],self.runner)
            if (existing if peer.get('mode')=='dhcp' else any(ipaddress.IPv4Address(x).is_link_local for x in existing)):
                self.status='Existing IPv4: unmanaged' if peer.get('mode')=='dhcp' else 'Existing IPv4LL: unmanaged';self.publish();return self.interface
            self.folder.mkdir(parents=True,exist_ok=True);self.folder.chmod(0o700)
            token=uuid.uuid4().hex
            atomic(self.folder/'lease',dict(token=token,name=peer['name'],index=peer['index'],mac=peer['mac'],address=None,mode=peer.get('mode','ipv4ll')))
            # Cleanup ownership starts only after the lease exists. Otherwise
            # an initial write failure leaves an unrecoverable missing lease.
            self.token=token
            self.runner(['/sbin/ip','link','set','dev',peer['name'],'up'])
            runtime=self.app/'host-runtime-v1'
            env=dict(os.environ,LD_LIBRARY_PATH=str(runtime/'lib'),S4_LINK_USB_STATE=str(self.folder),S4_LINK_USB_TOKEN=self.token)
            env.pop('LD_PRELOAD',None)
            logfile=self.run/'s4-link-usb-host.log'
            if logfile.exists() and logfile.stat().st_size>256000:logfile.unlink()
            with logfile.open('ab') as log:
                if peer.get('mode')=='dhcp':
                    client=self.root/'sbin/udhcpc'
                    if not client.is_file():raise ValueError('Move DHCP client missing')
                    args=[str(self.app/'link-ipv4ll-run'),str(client),'-f','-R','-i',peer['name'],'-s',str(self.app/'link-dhcp-action'),'-p',str(self.folder/'udhcpc.pid'),'-t','3','-T','3','-A','15']
                else:
                    args=[str(self.app/'link-ipv4ll-run'),str(runtime/'avahi-autoipd'),'--no-chroot','--no-drop-root','--force-bind',
                          '--script='+str(self.app/'link-ipv4ll-action'),'--',peer['name']]
                self.child=self.popen(args,env=env,stdout=log,stderr=log)
        address=None
        try:address=json.loads((self.folder/'lease').read_text()).get('address')
        except (OSError,ValueError):pass
        if peer.get('mode')=='dhcp':self.status=('Move ready '+address) if address else 'Move: waiting for DHCP' if self.child else 'Move: DHCP retry pending'
        else:self.status=('Ready '+address) if address else 'Claiming IPv4LL address' if self.child else 'IPv4LL retry pending'
        self.publish();return self.interface
