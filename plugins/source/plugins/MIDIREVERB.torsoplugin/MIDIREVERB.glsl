// OP-1 Midi-Reverb geometry, monochrome centered S-4 recovery display. GPL-3.0-only.
uniform vec2 resolution;
uniform sampler2D mv_text_pixels;
uniform float param1;uniform float param2;uniform float param3;uniform float param4;
uniform float param5;uniform float param6;uniform float param7;uniform float param8;
in vec2 uv;out vec4 color;
float box(vec2 p,vec2 a,vec2 b){vec2 d=max(a-p,p-b);return 1.0-smoothstep(-.35,.35,max(d.x,d.y));}
float edge(vec2 p,vec2 a,vec2 b){return (b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x);}
float shape0(vec2 p){bool inside=false;
if(((49.0>p.y)!=(52.0>p.y)) && p.x<(77.745-74.113)*(p.y-49.0)/(52.0-49.0)+74.113)inside=!inside;
if(((52.0>p.y)!=(55.0>p.y)) && p.x<(73.376-77.745)*(p.y-52.0)/(55.0-52.0)+77.745)inside=!inside;
if(((55.0>p.y)!=(52.0>p.y)) && p.x<(39.745-43.376)*(p.y-55.0)/(52.0-55.0)+43.376)inside=!inside;
if(((52.0>p.y)!=(49.0>p.y)) && p.x<(43.113-39.745)*(p.y-52.0)/(49.0-52.0)+39.745)inside=!inside;
return inside?1.0:0.0;}
float shape1(vec2 p){bool inside=false;
if(((57.0>p.y)!=(54.0>p.y)) && p.x<(77.499-74.131)*(p.y-57.0)/(54.0-57.0)+74.131)inside=!inside;
if(((54.0>p.y)!=(57.0>p.y)) && p.x<(80.131-77.499)*(p.y-54.0)/(57.0-54.0)+77.499)inside=!inside;
if(((57.0>p.y)!=(78.0>p.y)) && p.x<(77.552-80.131)*(p.y-57.0)/(78.0-57.0)+80.131)inside=!inside;
if(((78.0>p.y)!=(82.0>p.y)) && p.x<(73.061-77.552)*(p.y-78.0)/(82.0-78.0)+77.552)inside=!inside;
if(((82.0>p.y)!=(79.0>p.y)) && p.x<(71.429-73.061)*(p.y-82.0)/(79.0-82.0)+73.061)inside=!inside;
if(((79.0>p.y)!=(57.0>p.y)) && p.x<(74.131-71.429)*(p.y-79.0)/(57.0-79.0)+71.429)inside=!inside;
return inside?1.0:0.0;}
float shape2(vec2 p){bool inside=false;
if(((86.0>p.y)!=(83.0>p.y)) && p.x<(73.938-70.57)*(p.y-86.0)/(83.0-86.0)+70.57)inside=!inside;
if(((83.0>p.y)!=(86.0>p.y)) && p.x<(76.57-73.938)*(p.y-83.0)/(86.0-83.0)+73.938)inside=!inside;
if(((86.0>p.y)!=(107.0>p.y)) && p.x<(73.991-76.57)*(p.y-86.0)/(107.0-86.0)+76.57)inside=!inside;
if(((107.0>p.y)!=(111.0>p.y)) && p.x<(69.5-73.991)*(p.y-107.0)/(111.0-107.0)+73.991)inside=!inside;
if(((111.0>p.y)!=(108.0>p.y)) && p.x<(67.869-69.5)*(p.y-111.0)/(108.0-111.0)+69.5)inside=!inside;
if(((108.0>p.y)!=(86.0>p.y)) && p.x<(70.57-67.869)*(p.y-108.0)/(86.0-108.0)+67.869)inside=!inside;
return inside?1.0:0.0;}
float shape3(vec2 p){bool inside=false;
if(((109.0>p.y)!=(112.0>p.y)) && p.x<(70.378-66.746)*(p.y-109.0)/(112.0-109.0)+66.746)inside=!inside;
if(((112.0>p.y)!=(115.0>p.y)) && p.x<(66.009-70.378)*(p.y-112.0)/(115.0-112.0)+70.378)inside=!inside;
if(((115.0>p.y)!=(112.0>p.y)) && p.x<(32.378-36.009)*(p.y-115.0)/(112.0-115.0)+36.009)inside=!inside;
if(((112.0>p.y)!=(109.0>p.y)) && p.x<(35.746-32.378)*(p.y-112.0)/(109.0-112.0)+32.378)inside=!inside;
return inside?1.0:0.0;}
float shape4(vec2 p){bool inside=false;
if(((86.0>p.y)!=(83.0>p.y)) && p.x<(36.938-33.57)*(p.y-86.0)/(83.0-86.0)+33.57)inside=!inside;
if(((83.0>p.y)!=(86.0>p.y)) && p.x<(39.57-36.938)*(p.y-83.0)/(86.0-83.0)+36.938)inside=!inside;
if(((86.0>p.y)!=(108.0>p.y)) && p.x<(36.869-39.57)*(p.y-86.0)/(108.0-86.0)+39.57)inside=!inside;
if(((108.0>p.y)!=(111.0>p.y)) && p.x<(33.5-36.869)*(p.y-108.0)/(111.0-108.0)+36.869)inside=!inside;
if(((111.0>p.y)!=(108.0>p.y)) && p.x<(30.869-33.5)*(p.y-111.0)/(108.0-111.0)+33.5)inside=!inside;
if(((108.0>p.y)!=(86.0>p.y)) && p.x<(33.57-30.869)*(p.y-108.0)/(86.0-108.0)+30.869)inside=!inside;
return inside?1.0:0.0;}
float shape5(vec2 p){bool inside=false;
if(((57.0>p.y)!=(54.0>p.y)) && p.x<(40.499-37.131)*(p.y-57.0)/(54.0-57.0)+37.131)inside=!inside;
if(((54.0>p.y)!=(57.0>p.y)) && p.x<(43.131-40.499)*(p.y-54.0)/(57.0-54.0)+40.499)inside=!inside;
if(((57.0>p.y)!=(79.0>p.y)) && p.x<(40.429-43.131)*(p.y-57.0)/(79.0-57.0)+43.131)inside=!inside;
if(((79.0>p.y)!=(82.0>p.y)) && p.x<(37.061-40.429)*(p.y-79.0)/(82.0-79.0)+40.429)inside=!inside;
if(((82.0>p.y)!=(79.0>p.y)) && p.x<(34.429-37.061)*(p.y-82.0)/(79.0-82.0)+37.061)inside=!inside;
if(((79.0>p.y)!=(57.0>p.y)) && p.x<(37.131-34.429)*(p.y-79.0)/(57.0-79.0)+34.429)inside=!inside;
return inside?1.0:0.0;}
float shape6(vec2 p){bool inside=false;
if(((79.0>p.y)!=(82.0>p.y)) && p.x<(73.061-70.429)*(p.y-79.0)/(82.0-79.0)+70.429)inside=!inside;
if(((82.0>p.y)!=(85.0>p.y)) && p.x<(69.693-73.061)*(p.y-82.0)/(85.0-82.0)+73.061)inside=!inside;
if(((85.0>p.y)!=(82.0>p.y)) && p.x<(37.061-39.693)*(p.y-85.0)/(82.0-85.0)+39.693)inside=!inside;
if(((82.0>p.y)!=(79.0>p.y)) && p.x<(40.429-37.061)*(p.y-82.0)/(79.0-82.0)+37.061)inside=!inside;
return inside?1.0:0.0;}
float shape7(vec2 p){bool inside=false;
if(((49.0>p.y)!=(52.0>p.y)) && p.x<(136.745-133.113)*(p.y-49.0)/(52.0-49.0)+133.113)inside=!inside;
if(((52.0>p.y)!=(55.0>p.y)) && p.x<(132.376-136.745)*(p.y-52.0)/(55.0-52.0)+136.745)inside=!inside;
if(((55.0>p.y)!=(52.0>p.y)) && p.x<(98.745-102.376)*(p.y-55.0)/(52.0-55.0)+102.376)inside=!inside;
if(((52.0>p.y)!=(49.0>p.y)) && p.x<(102.113-98.745)*(p.y-52.0)/(49.0-52.0)+98.745)inside=!inside;
return inside?1.0:0.0;}
float shape8(vec2 p){bool inside=false;
if(((57.0>p.y)!=(54.0>p.y)) && p.x<(136.499-133.131)*(p.y-57.0)/(54.0-57.0)+133.131)inside=!inside;
if(((54.0>p.y)!=(57.0>p.y)) && p.x<(139.131-136.499)*(p.y-54.0)/(57.0-54.0)+136.499)inside=!inside;
if(((57.0>p.y)!=(78.0>p.y)) && p.x<(136.552-139.131)*(p.y-57.0)/(78.0-57.0)+139.131)inside=!inside;
if(((78.0>p.y)!=(82.0>p.y)) && p.x<(132.061-136.552)*(p.y-78.0)/(82.0-78.0)+136.552)inside=!inside;
if(((82.0>p.y)!=(79.0>p.y)) && p.x<(130.429-132.061)*(p.y-82.0)/(79.0-82.0)+132.061)inside=!inside;
if(((79.0>p.y)!=(57.0>p.y)) && p.x<(133.131-130.429)*(p.y-79.0)/(57.0-79.0)+130.429)inside=!inside;
return inside?1.0:0.0;}
float shape9(vec2 p){bool inside=false;
if(((86.0>p.y)!=(83.0>p.y)) && p.x<(132.938-129.57)*(p.y-86.0)/(83.0-86.0)+129.57)inside=!inside;
if(((83.0>p.y)!=(86.0>p.y)) && p.x<(135.57-132.938)*(p.y-83.0)/(86.0-83.0)+132.938)inside=!inside;
if(((86.0>p.y)!=(107.0>p.y)) && p.x<(132.991-135.57)*(p.y-86.0)/(107.0-86.0)+135.57)inside=!inside;
if(((107.0>p.y)!=(111.0>p.y)) && p.x<(128.5-132.991)*(p.y-107.0)/(111.0-107.0)+132.991)inside=!inside;
if(((111.0>p.y)!=(108.0>p.y)) && p.x<(126.869-128.5)*(p.y-111.0)/(108.0-111.0)+128.5)inside=!inside;
if(((108.0>p.y)!=(86.0>p.y)) && p.x<(129.57-126.869)*(p.y-108.0)/(86.0-108.0)+126.869)inside=!inside;
return inside?1.0:0.0;}
float shape10(vec2 p){bool inside=false;
if(((109.0>p.y)!=(112.0>p.y)) && p.x<(129.378-125.746)*(p.y-109.0)/(112.0-109.0)+125.746)inside=!inside;
if(((112.0>p.y)!=(115.0>p.y)) && p.x<(125.009-129.378)*(p.y-112.0)/(115.0-112.0)+129.378)inside=!inside;
if(((115.0>p.y)!=(112.0>p.y)) && p.x<(91.378-95.009)*(p.y-115.0)/(112.0-115.0)+95.009)inside=!inside;
if(((112.0>p.y)!=(109.0>p.y)) && p.x<(94.746-91.378)*(p.y-112.0)/(109.0-112.0)+91.378)inside=!inside;
return inside?1.0:0.0;}
float shape11(vec2 p){bool inside=false;
if(((86.0>p.y)!=(83.0>p.y)) && p.x<(95.938-92.57)*(p.y-86.0)/(83.0-86.0)+92.57)inside=!inside;
if(((83.0>p.y)!=(86.0>p.y)) && p.x<(98.57-95.938)*(p.y-83.0)/(86.0-83.0)+95.938)inside=!inside;
if(((86.0>p.y)!=(108.0>p.y)) && p.x<(95.869-98.57)*(p.y-86.0)/(108.0-86.0)+98.57)inside=!inside;
if(((108.0>p.y)!=(111.0>p.y)) && p.x<(92.5-95.869)*(p.y-108.0)/(111.0-108.0)+95.869)inside=!inside;
if(((111.0>p.y)!=(108.0>p.y)) && p.x<(89.869-92.5)*(p.y-111.0)/(108.0-111.0)+92.5)inside=!inside;
if(((108.0>p.y)!=(86.0>p.y)) && p.x<(92.57-89.869)*(p.y-108.0)/(86.0-108.0)+89.869)inside=!inside;
return inside?1.0:0.0;}
float shape12(vec2 p){bool inside=false;
if(((57.0>p.y)!=(54.0>p.y)) && p.x<(99.499-96.131)*(p.y-57.0)/(54.0-57.0)+96.131)inside=!inside;
if(((54.0>p.y)!=(57.0>p.y)) && p.x<(102.131-99.499)*(p.y-54.0)/(57.0-54.0)+99.499)inside=!inside;
if(((57.0>p.y)!=(79.0>p.y)) && p.x<(99.429-102.131)*(p.y-57.0)/(79.0-57.0)+102.131)inside=!inside;
if(((79.0>p.y)!=(82.0>p.y)) && p.x<(96.061-99.429)*(p.y-79.0)/(82.0-79.0)+99.429)inside=!inside;
if(((82.0>p.y)!=(79.0>p.y)) && p.x<(93.429-96.061)*(p.y-82.0)/(79.0-82.0)+96.061)inside=!inside;
if(((79.0>p.y)!=(57.0>p.y)) && p.x<(96.131-93.429)*(p.y-79.0)/(57.0-79.0)+93.429)inside=!inside;
return inside?1.0:0.0;}
float shape13(vec2 p){bool inside=false;
if(((79.0>p.y)!=(82.0>p.y)) && p.x<(132.061-129.429)*(p.y-79.0)/(82.0-79.0)+129.429)inside=!inside;
if(((82.0>p.y)!=(85.0>p.y)) && p.x<(128.693-132.061)*(p.y-82.0)/(85.0-82.0)+132.061)inside=!inside;
if(((85.0>p.y)!=(82.0>p.y)) && p.x<(96.061-98.693)*(p.y-85.0)/(82.0-85.0)+98.693)inside=!inside;
if(((82.0>p.y)!=(79.0>p.y)) && p.x<(99.429-96.061)*(p.y-82.0)/(79.0-82.0)+96.061)inside=!inside;
return inside?1.0:0.0;}
int mask(int n){if(n==0)return 63;if(n==1)return 6;if(n==2)return 91;if(n==3)return 79;if(n==4)return 102;if(n==5)return 109;if(n==6)return 125;if(n==7)return 7;if(n==8)return 127;return 111;}
void main(){
 vec2 p=vec2(160.0+(uv.x-.5)*160.0*resolution.x/max(resolution.y,1.0),(1.0-uv.y)*160.0);
 int bank=int(clamp(floor(param1+.5)-1.0,0.0,2.0));int count=bank==0?63:bank==1?100:64;
 int index=int(clamp(floor(param2+.5),0.0,float(count-1)));
 int number=index+(bank==1?0:1);int program=index+(bank==0?0:bank==1?63:163);
 int digits[2]=int[2](mask(number/10),mask(number%10));float ink=0.0;float red=0.0;
 // Original OP-1 segment size, centered horizontally.
 vec2 segmentPoint=p-vec2(75.0,-5.0);
if((digits[0] & 1)!=0)red=max(red,shape0(segmentPoint));
if((digits[0] & 2)!=0)red=max(red,shape1(segmentPoint));
if((digits[0] & 4)!=0)red=max(red,shape2(segmentPoint));
if((digits[0] & 8)!=0)red=max(red,shape3(segmentPoint));
if((digits[0] & 16)!=0)red=max(red,shape4(segmentPoint));
if((digits[0] & 32)!=0)red=max(red,shape5(segmentPoint));
if((digits[0] & 64)!=0)red=max(red,shape6(segmentPoint));
if((digits[1] & 1)!=0)red=max(red,shape7(segmentPoint));
if((digits[1] & 2)!=0)red=max(red,shape8(segmentPoint));
if((digits[1] & 4)!=0)red=max(red,shape9(segmentPoint));
if((digits[1] & 8)!=0)red=max(red,shape10(segmentPoint));
if((digits[1] & 16)!=0)red=max(red,shape11(segmentPoint));
if((digits[1] & 32)!=0)red=max(red,shape12(segmentPoint));
if((digits[1] & 64)!=0)red=max(red,shape13(segmentPoint));
vec2 t=(p-vec2(32.0,124.0))*2.0;float letter=0.0;
 ivec2 size=textureSize(mv_text_pixels,0);
 if(t.x>=0.0&&t.y>=0.0&&t.x<512.0&&t.y<48.0&&size.x>0&&size.y>0){
  int pixel=int(floor(t.y))*512+int(floor(t.x));ivec2 at=ivec2(pixel%size.x,pixel/size.x);
  if(at.y<size.y)letter=texelFetch(mv_text_pixels,at,0).r;
 }
 color=vec4(vec3(max(max(ink,red),letter)),1.0);}
