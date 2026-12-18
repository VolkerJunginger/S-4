"""Apply clock ownership and native transport telemetry to the hash-pinned MIDI splice, outside vendor sources."""


def splice(source):
    def replace(old,new):
        nonlocal source
        if source.count(old)!=1:raise ValueError('Recheck MIDI clock splice anchor: '+old[:60])
        source=source.replace(old,new)
    replace('#include <dlfcn.h>', '#include "../../link/daemon/clock_ownership.hpp"\n#include <dlfcn.h>')
    replace('    sockaddr_un a{};', '''    const int credentials=1;
    if(setsockopt(sock,SOL_SOCKET,SO_PASSCRED,&credentials,sizeof(credentials))) {
        ::close(sock);sock=-1;return;
    }
    sockaddr_un a{};''')
    replace('void drain() {  // socket -> queue (caller holds m)', '''std::mutex ownershipMutex;
int linkClockOwner() {
    std::lock_guard<std::mutex> guard(ownershipMutex);
    static uint64_t checked=0;static int pid=0;
    const auto now=s4link::midi::monotonicUs();
    if(!checked || now-checked>=100000) { pid=s4link::midi::owner(now);checked=now; }
    return pid;
}
void drain() {  // socket -> queue (caller holds m)''')
    replace('''        const ssize_t n = recv(sock, buf, sizeof buf, MSG_DONTWAIT);
        if (n <= 0) break;
        if (queue.size() < 512) queue.emplace_back(buf, buf + n);''','''        iovec io{buf,sizeof(buf)};
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(ucred))]{};
        msghdr message{};message.msg_iov=&io;message.msg_iovlen=1;
        message.msg_control=control;message.msg_controllen=sizeof(control);
        const ssize_t n=recvmsg(sock,&message,MSG_DONTWAIT);
        if(n<=0)break;
        if(message.msg_flags&(MSG_TRUNC|MSG_CTRUNC))continue;
        int sender=0;
        for(auto* c=CMSG_FIRSTHDR(&message);c;c=CMSG_NXTHDR(&message,c))
            if(c->cmsg_level==SOL_SOCKET && c->cmsg_type==SCM_CREDENTIALS && c->cmsg_len>=CMSG_LEN(sizeof(ucred))) {
                ucred credentials{};std::memcpy(&credentials,CMSG_DATA(c),sizeof(credentials));sender=credentials.pid;
            }
        const int owner=linkClockOwner();
        const size_t kept=owner && sender!=owner?s4link::midi::filter(buf,size_t(n)):size_t(n);
        if(kept && queue.size()<512)queue.emplace_back(buf,buf+kept);''')
    replace('}  // namespace\n\nextern "C" {','''// Filter physical MIDI before merging the authenticated Link clock. Other
// inputs retain notes, CC, SysEx, running status and non-clock real-time bytes.
thread_local bool filteredClockRead=false;
ssize_t readPhysical(int fd,void* buffer,size_t count) {
    static auto original=real<ReadFn>("read");
    const ssize_t n=original(fd,buffer,count);
    if(n<=0 || !isS4() || !maybeMidi(fd) || !linkClockOwner())return n;
    bool frames;
    { std::lock_guard<std::mutex> guard(m);frames=framed(fd); }
    auto* bytes=static_cast<uint8_t*>(buffer);
    const auto kept=frames?s4link::midi::filterFrames(bytes,size_t(n)):s4link::midi::filter(bytes,size_t(n));
    if(kept)return ssize_t(kept);
    filteredClockRead=true;errno=EAGAIN;return -1;
}
}  // namespace

extern "C" {''')
    replace('''ssize_t read(int fd, void* buf, size_t count) {
    static auto r = real<ReadFn>("read");''','''ssize_t readMerged(int fd, void* buf, size_t count) {
    auto r=readPhysical;''')
    replace('''int poll(pollfd* fds, nfds_t nfds, int timeout) {
    static auto r = real<PollFn>("poll");''','''ssize_t read(int fd,void* buf,size_t count) {
    for(;;) {
        filteredClockRead=false;
        const auto n=readMerged(fd,buf,count);
        if(n<0 && filteredClockRead && !(fcntl(fd,F_GETFL)&O_NONBLOCK))continue;
        return n;
    }
}

int poll(pollfd* fds, nfds_t nfds, int timeout) {
    static auto r = real<PollFn>("poll");''')
    replace('#include "../../link/daemon/clock_ownership.hpp"', '#include "../../link/daemon/clock_ownership.hpp"\n#include "../../link/daemon/factory_transport.hpp"')
    replace('std::mutex m;', '''std::mutex outputMutex;
std::atomic<int> outputFds[8] = {-1,-1,-1,-1,-1,-1,-1,-1};
s4link::factory::Writer* transportWriter=nullptr;
bool maybeOutput(int fd) {
    for(const auto& item:outputFds)if(item.load(std::memory_order_relaxed)==fd)return true;
    return false;
}
void trackOutput(int fd,int flags) {
    if((flags&O_ACCMODE)==O_RDONLY)return;
    std::lock_guard<std::mutex> guard(outputMutex);
    // Port setup, not the MIDI write callback, allocates/maps telemetry.
    if(!transportWriter)transportWriter=new s4link::factory::Writer;
    for(auto& item:outputFds) { int empty=-1;if(item.compare_exchange_strong(empty,fd))break; }
}
void forgetOutput(int fd) {
    for(auto& item:outputFds) { int value=fd;item.compare_exchange_strong(value,-1); }
}
std::mutex m;''')
    replace('    if ((flags & O_ACCMODE) == O_WRONLY) return;', '    trackOutput(fd,flags);\n    if ((flags & O_ACCMODE) == O_WRONLY) return;')
    replace('int close(int fd) {\n    static auto r = real<CloseFn>("close");', 'int close(int fd) {\n    static auto r = real<CloseFn>("close");\n    if(isS4() && maybeOutput(fd))forgetOutput(fd);')
    replace('ssize_t readMerged(int fd, void* buf, size_t count) {', '''ssize_t write(int fd,const void* bytes,size_t count) {
    static auto original=real<ssize_t (*)(int,const void*,size_t)>("write");
    if(!isS4() || !maybeOutput(fd))return original(fd,bytes,count);
    const auto stamp=s4link::factory::nowUs();
    const auto result=original(fd,bytes,count);const int saved=errno;
    if(result>0) {
        std::lock_guard<std::mutex> guard(outputMutex);
        if(transportWriter)transportWriter->bytes(static_cast<const uint8_t*>(bytes),size_t(result),stamp);
    }
    errno=saved;return result;
}

ssize_t readMerged(int fd, void* buf, size_t count) {''')
    return source
