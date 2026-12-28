// Fixed 1.5-second source-time view of BUBBLER's actual stereo delay ring.
precision highp int;
uniform vec2 resolution;
uniform sampler2D bubbler_pixels;
uniform float param1;
in vec2 uv;
out vec4 color;
float readValue(int i){
 ivec2 size=textureSize(bubbler_pixels,0);
 if(size.x<1||size.y<1||i/size.x>=size.y)return 0.0;
 return texelFetch(bubbler_pixels,ivec2(i%size.x,i/size.x),0).r;
}
float delayValue(float raw){
 float i=floor(max(raw,0.0)+.5)-1.0;
 return i<0.0?640.0:(i<99.0?20.0+i*10.0:1050.0+(i-99.0)*50.0);
}
float stroke(float d,float w){return 1.0-smoothstep(w,w+1.0,abs(d));}
// 5x7 monochrome pixel labels: L, R, NOW, -1.5 S and a left arrow.
int rowBits(int c,int row){
 const int rows[133]=int[133](
 16,16,16,16,16,16,31, 30,17,17,30,20,18,17,
 17,25,25,21,19,19,17, 14,17,17,17,17,17,14,
 17,17,17,21,21,21,10, 0,0,0,31,0,0,0,
 4,12,4,4,4,4,14, 0,0,0,0,0,0,4,
 31,16,16,30,1,1,30, 15,16,16,14,1,1,30,
 14,17,19,21,25,17,14, 14,17,1,2,4,8,31,
 30,1,1,14,1,1,30, 2,6,10,18,31,2,2,
 14,16,16,30,17,17,14, 31,1,2,4,8,8,8,
 14,17,17,14,17,17,14, 14,17,17,15,1,1,14,
 17,27,21,21,17,17,17);
 return rows[c*7+row];
}
float glyph(vec2 p,int c){
 ivec2 q=ivec2(floor(p));
 if(q.x<0||q.x>=5||q.y<0||q.y>=7)return 0.0;
 return float((rowBits(c,q.y)>>(4-q.x))&1);
}
float label(vec2 p,vec2 origin,int group,float scale){
 vec2 q=(p-origin)/scale;int cell=int(floor(q.x/6.0));
 if(q.x<0.0)return 0.0;
 int c=-1;
 if(group==0&&cell==0)c=0;
 if(group==1&&cell==0)c=1;
 if(group==2&&cell<3)c=cell+2;
 if(group==3&&cell<6){const int a[6]=int[6](5,6,7,8,-1,9);c=a[cell];}
 if(c<0)return 0.0;
 return glyph(vec2(mod(q.x,6.0),q.y),c);
}
int digit(int d){
 const int map[10]=int[10](10,6,11,12,13,8,14,15,16,17);
 return map[clamp(d,0,9)];
}
float timeLabel(vec2 p,vec2 origin,int ms,float scale){
 vec2 q=(p-origin)/scale;int cell=int(floor(q.x/6.0));
 if(q.x<0.0||cell>=8)return 0.0;
 int digits=ms>=1000?4:ms>=100?3:2;
 int c=-1;
 if(cell==0)c=5;
 else if(cell<=digits){
  int power=digits-cell,place=power==3?1000:power==2?100:power==1?10:1;
  c=digit((ms/place)%10);
 }else if(cell==digits+2)c=18;
 else if(cell==digits+3)c=9;
 if(c<0)return 0.0;
 return glyph(vec2(mod(q.x,6.0),q.y),c);
}
void main(){
 vec2 dim=max(resolution,vec2(1.0)),p=vec2(uv.x,1.0-uv.y)*dim;
 float left=.043*dim.x,right=.957*dim.x,span=right-left;
 float x=(p.x-left)/span,top=.075*dim.y,bottom=.585*dim.y,mid=(top+bottom)*.5;
 float marker=1.0-delayValue(param1)/1500.0;
 float edge=left+clamp(marker,0.0,1.0)*span;
 float ink=0.0,ready=readValue(633);
 if(p.x>=left&&p.x<=right){
  if(p.y>=top&&p.y<=bottom){
   float selected=float(x>=marker);
   ink=.075*selected;
   int bin=min(int(clamp(x,0.0,1.0)*300.0),299);
   float lo=ready>.5?clamp(readValue(bin*2),-1.0,0.0):0.0;
   float hi=ready>.5?clamp(readValue(bin*2+1),0.0,1.0):0.0;
   float halfHeight=(bottom-top)*.48;
   float wave=1.0-smoothstep(0.0,1.0,max(mid-hi*halfHeight-p.y,p.y-(mid-lo*halfHeight)));
   ink=max(ink,mix(.32,.94,selected)*wave);
   ink=max(ink,.55*stroke(p.x-edge,.4));
   ink=max(ink,.75*stroke(p.x-right,.4));
  }
  for(int side=0;side<2;++side){
   float base=(.79+.145*float(side))*dim.y;
   ink=max(ink,.22*stroke(p.y-base,.25));
   if(ready<.5||abs(p.y-base)>.065*dim.y)continue;
   for(int i=0;i<8;++i){
    int k=600+2*(side*8+i);
    float head=readValue(k),end=readValue(k+1);
    if(head<=-99.0)continue;
    float a=left+head*span,b=left+end*span;
    float y=base+float(i%3-1)*min(7.0,.023*dim.y);
    float trail=stroke(p.y-y,.45)*float(p.x>=min(a,b)&&p.x<=max(a,b));
    float tick=stroke(p.x-b,.45)*float(abs(p.y-y)<3.0);
    ink=max(ink,.58*max(trail,tick));
    if(head>=0.0&&head<=1.0){
     float d=length(p-vec2(a,y)),r=min(5.5,.018*dim.y);
     if(d<r-1.0)ink=0.0;
     ink=max(ink,.94*stroke(d-r,.55));
    }
   }
  }
 }
 float scale=max(1.0,floor(dim.y/145.0));
 ink=max(ink,.67*label(p,vec2(left,.635*dim.y),3,scale));
 ink=max(ink,.85*label(p,vec2(right-17.0*scale,.635*dim.y),2,scale));
 ink=max(ink,.8*label(p,vec2(left-9.0*scale,.79*dim.y-3.5*scale),0,scale));
 ink=max(ink,.8*label(p,vec2(left-9.0*scale,.935*dim.y-3.5*scale),1,scale));
 // Avoid colliding with fixed end labels when the boundary is near an edge.
 if(marker>.12&&marker<.88){
  int ms=int(delayValue(param1));
  float width=(ms>=1000?8.0:ms>=100?7.0:6.0)*6.0*scale;
  ink=max(ink,.9*timeLabel(p,vec2(edge-width*.5,.635*dim.y),ms,scale));
 }
 // A left-pointing chevron indicates that TIME exceeds the visible history.
 if(marker<0.0){
  vec2 q=p-vec2(left+5.0,.675*dim.y);
  if(abs(q.y)<5.0)ink=max(ink,.85*stroke(q.x-abs(q.y),.6));
 }
 color=vec4(vec3(clamp(ink,0.0,1.0)),1.0);
}
