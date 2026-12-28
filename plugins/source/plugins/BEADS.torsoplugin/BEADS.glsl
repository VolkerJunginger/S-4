precision highp int;
uniform sampler2D beads_pixels;
uniform float beads_sample,beads_live,beads_playing,beads_playhead,beads_target;
uniform float beads_window_start,beads_window_end;
uniform float beads_grain0,beads_grain1,beads_grain2,beads_grain3;
uniform float beads_grain4,beads_grain5,beads_grain6,beads_grain7;
// ESC_CODE BEADS: stationary grain field and sample overview. MIT.
uniform vec2 resolution;
uniform float freeze_state;
uniform float param1;uniform float param2;uniform float param3;uniform float param4;
uniform float param5;uniform float param6;uniform float param7;uniform float param8;
uniform float param9;uniform float param10;uniform float param11;uniform float param12;
uniform float param13;uniform float param14;uniform float param15;uniform float param16;
in vec2 uv;out vec4 color;
float hash(float n){return fract(sin(n*127.1+311.7)*43758.5453);}
// Path state occupies the first 4104 values, same transport as Cornflakes.
float peak(int n){
 ivec2 size=textureSize(beads_pixels,0);
 if(size.x<1||size.y<1)return 0.0;
 int i=4104+n;
 if(i/size.x>=size.y)return 0.0;
 return texelFetch(beads_pixels,ivec2(i%size.x,i/size.x),0).r;
}
float lineMask(float distance,float width,float pixel){
 return 1.0-smoothstep(width,width+pixel,abs(distance));
}
float sampleView(vec2 p){
 const float left=.043,right=.957;
 if(p.x<left||p.x>right||p.y<.04||p.y>.93)return 0.0;
 float x=(p.x-left)/(right-left);
 float px=1.0/(max(resolution.x,1.0)*(right-left));
 float py=1.0/max(resolution.y,1.0);
 float selected=float(x>=beads_window_start&&x<=beads_window_end);
 float ink=0.0;
 if(p.y<=.69){
  ink=.035*selected+.08*float(beads_target>=0.0)*lineMask(x-beads_target,.017,px);
  int bin=min(int(x*256.0),255);
  float low=.36-clamp(peak(bin*2+1),0.0,1.0)*.32;
  float high=.36-clamp(peak(bin*2),-1.0,0.0)*.32;
  float bars=mix(.29,.64,selected)*(1.0-smoothstep(0.0,py,max(low-p.y,p.y-high)));
  ink=max(ink,max(bars,.16*lineMask(p.y-.36,0.0,py)));
  float head=lineMask(x-beads_playhead,px*.4,px);
  float pointer=lineMask(x-beads_playhead,max(0.0,.073-p.y)*.45,px);
  ink=max(ink,(beads_playing>.5?.96:.44)*max(head,float(p.y<.073)*pointer));
 }
 if(beads_playing>.5&&p.y>.725){
  float grains[8]=float[8](beads_grain0,beads_grain1,beads_grain2,beads_grain3,
                          beads_grain4,beads_grain5,beads_grain6,beads_grain7);
  for(int i=0;i<8;i++){
   if(grains[i]<0.0)continue;
   int encoded=int(grains[i]);
   float a=float(encoded&255)/255.0,b=float((encoded>>8)&255)/255.0,c=float((encoded>>16)&255)/255.0;
   float y=.75+.072*float(i%3);
   float horizontal=lineMask(p.y-y,py*.4,py)*float(x>=a&&x<=c);
   float ends=max(lineMask(x-a,px*.45,px),lineMask(x-c,px*.45,px))*float(abs(p.y-y)<py*3.0);
   float readhead=lineMask(x-b,px*.8,px)*float(abs(p.y-y)<py*7.0);
   ink=max(ink,max(.76*max(horizontal,ends),.99*readhead));
  }
 }
 return ink;
}
void main(){if(beads_sample>.5||beads_live>.5){float ink=sampleView(vec2(uv.x,1.0-uv.y));color=vec4(vec3(ink),1.0);return;}vec2 p=(uv-.5)*vec2(resolution.x/max(resolution.y,1.0),1.0);float aa=1.0/max(resolution.y,1.0);float ink=0.0;
 float density=abs(clamp(param4,0.0,100.0)-50.0)*.02;float count=4.0+20.0*density;
 float spread=.14+.25*abs(param9-100.0)/100.0;float size=.012+.04*clamp(param2/100.0,0.0,1.0);float shape=clamp(param5/100.0,0.0,1.0);
 for(int i=0;i<24;++i){if(float(i)>=count)break;float n=float(i);float x=(n/max(count-1.0,1.0)-.5)*1.95+(param1-50.0)*.001;
  float y=(hash(n+3.0)-.5)*spread*2.0+param3*.0015;
  float radius=size*(.35+.65*hash(n+71.0));vec2 q=p-vec2(x,y);q.x*=.8+.4*shape;
  float distance=length(q);float disc=1.0-smoothstep(radius-aa,radius+aa,distance);
  float ring=1.0-smoothstep(.003-aa,.003+aa,abs(distance-radius));ink=max(ink,mix(disc,ring,shape));
 }
 if(freeze_state>.5)ink=1.0-ink;color=vec4(vec3(ink),1.0);}
