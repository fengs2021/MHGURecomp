// Standalone test of the WebDAV PUT path (same logic as runtime/webdav.c)
#include <windows.h>
#include <winhttp.h>
#include <wchar.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#pragma comment(lib, "winhttp.lib")

static wchar_t *widen(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)calloc(n ? (size_t)n : 1, sizeof *w);
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

static int dav_put(const char *url, const char *user, const char *pass, const unsigned char *data, size_t len) {
    HINTERNET ses=NULL, con=NULL, req=NULL;
    wchar_t *wurl=widen(url), *wagent=widen("MHGURecomp-WebDAV/1.0");
    wchar_t host[256], path[2048], extra[2048];
    URL_COMPONENTS u; memset(&u,0,sizeof u); u.dwStructSize=sizeof u;
    u.lpszHostName=host; u.dwHostNameLength=256;
    u.lpszUrlPath=path; u.dwUrlPathLength=2048;
    u.lpszExtraInfo=extra; u.dwExtraInfoLength=2048;
    if(!wurl||!WinHttpCrackUrl(wurl,0,0,&u)){printf("bad url\n");return -1;}
    wcsncat(path,extra,2047-wcslen(path));
    ses=WinHttpOpen(wagent,WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(!ses){printf("open fail %lu\n",GetLastError());return -1;}
    WinHttpSetTimeouts(ses,15000,15000,15000,15000);
    con=WinHttpConnect(ses,host,u.nPort,0);
    if(!con){printf("connect fail %lu\n",GetLastError());return -1;}
    req=WinHttpOpenRequest(con,L"PUT",path,NULL,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,
                           u.nScheme==INTERNET_SCHEME_HTTPS?WINHTTP_FLAG_SECURE:0);
    if(!req){printf("req fail\n");return -1;}
    char auth[1024]; auth[0]=0;
    if(user&&*user){
        char raw[512]; snprintf(raw,sizeof raw,"%s:%s",user,pass?pass:"");
        static const char t[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        char b64[700]; size_t n=strlen(raw),j=0;
        for(size_t i=0;i<n;i+=3){unsigned v=(unsigned char)raw[i]<<16;
            if(i+1<n)v|=(unsigned char)raw[i+1]<<8; if(i+2<n)v|=(unsigned char)raw[i+2];
            b64[j++]=t[(v>>18)&63]; b64[j++]=t[(v>>12)&63];
            b64[j++]=i+1<n?t[(v>>6)&63]:'='; b64[j++]=i+2<n?t[v&63]:'=';}
        b64[j]=0; snprintf(auth,sizeof auth,"Authorization: Basic %s\r\n",b64);
    }
    wchar_t *wh=auth[0]?widen(auth):NULL;
    BOOL ok=WinHttpSendRequest(req,wh,wh?(DWORD)-1L:0,(LPVOID)data,(DWORD)len,(DWORD)len,0);
    if(!ok){printf("send fail %lu\n",GetLastError());return -1;}
    if(!WinHttpReceiveResponse(req,NULL)){printf("recv fail %lu\n",GetLastError());return -1;}
    DWORD st=0,sz=sizeof st;
    WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&st,&sz,WINHTTP_NO_HEADER_INDEX);
    printf("PUT %s -> HTTP %lu\n",url,(unsigned long)st);
    WinHttpCloseHandle(req);WinHttpCloseHandle(con);WinHttpCloseHandle(ses);
    free(wurl);free(wagent);free(wh);
    return (int)st;
}

int main(int argc,char**argv){
    if(argc<6){printf("usage: %s <url> <user> <pass> <file> <remote>\n",argv[0]);return 2;}
    FILE*f=fopen(argv[4],"rb"); if(!f){printf("no file\n");return 2;}
    fseek(f,0,SEEK_END); long len=ftell(f); fseek(f,0,SEEK_SET);
    unsigned char*buf=(unsigned char*)malloc((size_t)len?len:1);
    fread(buf,1,len,f); fclose(f);
    char full[2048]; snprintf(full,sizeof full,"%s/%s",argv[1],argv[5]);
    int st=dav_put(full,argv[2],argv[3],buf,(size_t)len);
    free(buf);
    printf(st>=200&&st<300?"RESULT: OK\n":"RESULT: FAIL\n");
    return st>=200&&st<300?0:1;
}
