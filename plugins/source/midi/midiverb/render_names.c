#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char**argv){
 if(argc!=4)return 2;const int w=512,h=48;unsigned char* pixels=calloc(w*h,1);
 CGDataProviderRef data=CGDataProviderCreateWithFilename(argv[1]);CGFontRef graphics=data?CGFontCreateWithDataProvider(data):NULL;CTFontRef font=graphics?CTFontCreateWithGraphicsFont(graphics,32,NULL,NULL):NULL;if(!font)return 3;
 CGContextRef ctx=CGBitmapContextCreate(pixels,w,h,8,w,NULL,kCGImageAlphaOnly);if(!ctx)return 4;
 const void* keys[]={kCTFontAttributeName,kCTForegroundColorFromContextAttributeName};const void* values[]={font,kCFBooleanTrue};CFDictionaryRef attrs=CFDictionaryCreate(NULL,keys,values,2,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
 FILE* input=fopen(argv[2],"r");FILE* out=fopen(argv[3],"wb");if(!input||!out)return 5;char name[256];int count=0;double maxwidth=0;
 while(fgets(name,sizeof(name),input)){
  name[strcspn(name,"\r\n")]=0;CFStringRef text=CFStringCreateWithCString(NULL,name,kCFStringEncodingUTF8);CFAttributedStringRef attr=CFAttributedStringCreate(NULL,text,attrs);CTLineRef line=CTLineCreateWithAttributedString(attr);double width=CTLineGetTypographicBounds(line,NULL,NULL,NULL);if(width>508)return 6;if(width>maxwidth)maxwidth=width;
  CGContextClearRect(ctx,CGRectMake(0,0,w,h));CGContextSetGrayFillColor(ctx,1,1);CGContextSetTextPosition(ctx,(w-width)/2,12);CTLineDraw(line,ctx);CGContextFlush(ctx);fwrite(pixels,1,w*h,out);count++;CFRelease(line);CFRelease(attr);CFRelease(text);
 }
 fclose(input);fclose(out);CFRelease(attrs);CGContextRelease(ctx);CFRelease(font);CGFontRelease(graphics);CGDataProviderRelease(data);free(pixels);fprintf(stderr,"Rendered %d labels, max width %.2fpx\n",count,maxwidth);return count==227?0:7;
}
