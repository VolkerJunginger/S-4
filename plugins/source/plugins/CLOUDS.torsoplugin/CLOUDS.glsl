precision highp int;
uniform sampler2D clouds_pixels;
uniform float clouds_sample,clouds_live,clouds_playing,clouds_playhead,clouds_target;
uniform float clouds_window_start,clouds_window_end;
uniform float clouds_grain0,clouds_grain1,clouds_grain2,clouds_grain3;
uniform float clouds_grain4,clouds_grain5,clouds_grain6,clouds_grain7;
// Broken-arc Clouds motif: ESC_CODE, after Emilie Gillet. CC BY-SA3.0.
uniform vec2 resolution;
uniform float freeze_state;
uniform float param1;uniform float param2;uniform float param3;uniform float param4;
uniform float param5;uniform float param6;uniform float param7;uniform float param8;
in vec2 uv;out vec4 color;
float aa;
float arc(vec2 p,vec2 c,float r,float start,float span,float w){
 vec2 q=p-c;float end=start+span;
 float before=dot(q,vec2(-sin(start),cos(start)));
 float after=dot(q,vec2(sin(end),-cos(end)));
 float d=max(abs(length(q)-r)-w,max(-before,-after));
 return 1.0-smoothstep(-aa,aa,d);
}
float dotGrain(vec2 p,vec2 c,float r){return 1.0-smoothstep(r-aa,r+aa,length(p-c));}
// Path state occupies the first 4104 values, same transport as Cornflakes.
float peak(int n){
 ivec2 size=textureSize(clouds_pixels,0);
 if(size.x<1||size.y<1)return 0.0;
 int i=4104+n;
 if(i/size.x>=size.y)return 0.0;
 return texelFetch(clouds_pixels,ivec2(i%size.x,i/size.x),0).r;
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
 float selected=float(x>=clouds_window_start&&x<=clouds_window_end);
 float ink=0.0;
 if(p.y<=.69){
  ink=.035*selected+.08*float(clouds_target>=0.0)*lineMask(x-clouds_target,.017,px);
  int bin=min(int(x*256.0),255);
  float low=.36-clamp(peak(bin*2+1),0.0,1.0)*.32;
  float high=.36-clamp(peak(bin*2),-1.0,0.0)*.32;
  float bars=mix(.29,.64,selected)*(1.0-smoothstep(0.0,py,max(low-p.y,p.y-high)));
  ink=max(ink,max(bars,.16*lineMask(p.y-.36,0.0,py)));
  float head=lineMask(x-clouds_playhead,px*.4,px);
  float pointer=lineMask(x-clouds_playhead,max(0.0,.073-p.y)*.45,px);
  ink=max(ink,(clouds_playing>.5?.96:.44)*max(head,float(p.y<.073)*pointer));
 }
 if(clouds_playing>.5&&p.y>.725){
  float grains[8]=float[8](clouds_grain0,clouds_grain1,clouds_grain2,clouds_grain3,
                          clouds_grain4,clouds_grain5,clouds_grain6,clouds_grain7);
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
void main(){if(clouds_sample>.5||clouds_live>.5){float ink=sampleView(vec2(uv.x,1.0-uv.y));color=vec4(vec3(ink),1.0);return;}
 vec2 p=(uv-.5)*vec2(resolution.x/max(resolution.y,1.0),1.0);aa=1.0/max(resolution.y,1.0);
 float shift=(clamp(param1,0.0,100.0)-50.0)*.002;
 float size=.75+.5*clamp(param2/100.0,0.0,1.0);
 float turn=clamp(param3,-24.0,24.0)*.015;
 float grains=3.0+5.0*clamp(param4/100.0,0.0,1.0);
 float width=.010+.012*clamp(param5/100.0,0.0,1.0);float ink=0.0;
 ink=max(ink,arc(p,vec2(-.92+shift*.2,-.05),.19*size,.52+turn,2.1,width));
 ink=max(ink,arc(p,vec2(-.47-shift,.18),.10*size,4.85-turn,1.40,width*.8));
 ink=max(ink,arc(p,vec2(-.29+shift,-.22),.19*size,.61+turn,1.92,width));
 if(grains>3.0)ink=max(ink,arc(p,vec2(.34-shift*.4,-.01),.22*size,.35-turn,2.20,width));
 if(grains>4.0)ink=max(ink,arc(p,vec2(.68+shift,.02),.14*size,3.8+turn,1.95,width*.8));
 if(grains>5.0)ink=max(ink,arc(p,vec2(1.02-shift*.2,-.05),.17*size,-.05+turn,1.50,width));
 if(grains>6.0)ink=max(ink,arc(p,vec2(.86-shift*.5,.13),.08*size,1.75-turn,1.00,width*.7));
 ink=max(ink,dotGrain(p,vec2(-.67-shift*.4,-.035),.014));
 if(grains>4.0)ink=max(ink,dotGrain(p,vec2(.04+shift,.17),.014));
 if(grains>5.0)ink=max(ink,dotGrain(p,vec2(.91-shift,-.10),.014));
 if(freeze_state>.5)ink=1.0-ink;color=vec4(vec3(ink),1.0);
}
