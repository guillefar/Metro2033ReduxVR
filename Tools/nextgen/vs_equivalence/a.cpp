#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#include <set>
#include <string>
#include <vector>
static unsigned char pad[0x1400000];
int main(){pad[GetTickCount()%9]=1;ID3D11Device*d=0;((PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryA("d3d11.dll"),"D3D11CreateDevice"))(0,D3D_DRIVER_TYPE_HARDWARE,0,0,0,0,7,&d,0,0);if(!d)return 3;
FILE*f=fopen("vs.bin","rb"),*o=fopen("map.txt","w");unsigned n,i=0;std::set<std::string>seen;while(fread(&n,4,1,f)==1){std::vector<char>b(n);fread(b.data(),1,n,f);ID3D11VertexShader*v=0;d->CreateVertexShader(b.data(),n,0,&v);
WIN32_FIND_DATAA w;char pat[99];sprintf(pat,"vr_singlepass_cache\\*_%u.bin",n);HANDLE h=FindFirstFileA(pat,&w);std::string got="-";unsigned sz=0;if(h!=INVALID_HANDLE_VALUE){do{if(seen.insert(w.cFileName).second){got=w.cFileName;sz=w.nFileSizeLow;}}while(FindNextFileA(h,&w));FindClose(h);}
fprintf(o,"%u %s %u\n",i++,got.c_str(),sz);}fclose(o);ExitProcess(0);}
