#pragma once
// All network and camera operations stay off the window message thread.
enum Action {QUALITY=1,LENS,FOCUS,DARKER,LIGHTER,PAUSE,FULL};
static int dpi=96,hover=0;
static bool fullscreen=false,detail=false;
static RECT restored={},buttons[10]={};
static HFONT normal,medium,brand;
static int px(int n){return MulDiv(n,dpi,96);}
static DWORD WINAPI controlWork(void*){
    HANDLE waits[]={stopEvent,actions};
    while(WaitForMultipleObjects(2,waits,FALSE,INFINITE)==WAIT_OBJECT_0+1){
        int what=InterlockedExchange(&command,0);
        if(online!=1||paused||!what)continue;
        Phone control;
        wchar_t path[48]={};
        if(!readSettings(control))continue;
        switch(what){
            case LENS:wcscpy(path,front?L"/lens/back":L"/lens/front");break;
            case FOCUS:wcscpy(path,L"/focus");break;
            case DARKER:case LIGHTER:
                swprintf(path,48,L"/exposure/%ld",exposure+(what==LIGHTER?1:-1));break;
        }
        BYTE result[128]={};
        if(!closing&&path[0]&&control.fetch(path,result,127)){
            if(what==FOCUS)focusOK=1;
            if(what==LENS)resetStats();
            readSettings(control);
        }
        PostMessageW(window,UPDATE,0,0);
    }
    return 0;
}
static void fontSet(){
    auto font=[](int h,int weight){return CreateFontW(-px(h),0,0,0,weight,0,0,0,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");};
    if(normal){DeleteObject(normal);DeleteObject(medium);DeleteObject(brand);}
    normal=font(13,400);medium=font(13,600);brand=font(16,700);
}
static void fill(HDC dc,RECT r,COLORREF color,int radius=0){
    HGDIOBJ pen=SelectObject(dc,GetStockObject(NULL_PEN));
    HGDIOBJ old=SelectObject(dc,GetStockObject(DC_BRUSH));SetDCBrushColor(dc,color);
    if(radius)RoundRect(dc,r.left,r.top,r.right+1,r.bottom+1,px(radius),px(radius));
    else FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    SelectObject(dc,old);SelectObject(dc,pen);
}
static void label(HDC dc,RECT r,LPCWSTR str,HFONT f,COLORREF color,UINT align=DT_CENTER){
    auto old=SelectObject(dc,f);SetTextColor(dc,color);SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,str,-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|align);SelectObject(dc,old);
}
static const COLORREF bg=RGB(17,21,27),fg=RGB(237,241,245),dim=RGB(163,180,194),mint=RGB(108,230,198);
static const wchar_t* messages[]={L10n(L"正在连接手机…",L"Connecting…"),L10n(L"已连接",L"Connected"),L10n(L"等待手机打开 AirLens…",L"Open AirLens on your phone…"),L10n(L"摄像头正在使用中",L"Camera in use"),L10n(L"显卡初始化失败",L"GPU initialization failed"),L10n(L"已暂停 · 相机已释放",L"Paused · Camera released")};
static void chrome(HWND h,HDC dc,RECT r){
    int w=r.right,b=r.bottom;
    fill(dc,r,RGB(5,8,11));
    if(!fullscreen){
        int t=px(45),a=b-px(58);
        fill(dc,{0,0,w,t},bg);fill(dc,{0,a,w,b},bg);
        label(dc,{px(16),0,px(95),t},L"AirLens",brand,fg,DT_LEFT);
        fill(dc,{px(99),px(19),px(106),px(26)},online==1?mint:dim,8);
        label(dc,{px(114),0,px(330),t},online==1?(front?L10n(L"前置镜头",L"Front camera"):L10n(L"后置镜头",L"Rear camera")):messages[online],normal,online==1?mint:dim,DT_LEFT);
        if(online==1&&detail){
            LONG n=n10;
            wchar_t stats[160]={};
            if(n)swprintf(stats,160,L10n(L"%ld 帧    中位 %ld ms    P95 %ld ms    <100 ms  %.1f%%",L"%ld frames    Median %ld ms    P95 %ld ms    <100 ms  %.1f%%"),n,median10,p9510,100.*below10/n);
            else wcscpy(stats,L10n(L"等待 Windows 呈现统计…",L"Waiting for Windows presentation data…"));
            label(dc,{px(215),0,w-px(130),t},stats,normal,fg,DT_RIGHT);
        }else if(online==1){
            wchar_t s[128]={};
            swprintf(s,128,L"1440×1080    %ls    %.1f fps",hardware?L"GPU":L"CPU",rate/10.);
            label(dc,{w-px(431),0,w-px(248),t},s,normal,dim,DT_RIGHT);
            if(latency>0&&latency<5000)
                swprintf(s,128,L"%ls %ld ms",measured?L10n(L"呈现",L"Shown"):L10n(L"提交",L"Submit"),latency);
            else wcscpy(s,L10n(L"计时中",L"Measuring"));
            label(dc,{w-px(240),0,w-px(135),t},s,medium,fg);
        }
        auto button=[&](int id,RECT rect,const wchar_t* text,bool primary=false){
            buttons[id]=rect;
            COLORREF c=primary?(hover==id?RGB(42,99,93):RGB(29,71,69)):(hover==id?RGB(58,73,86):RGB(34,43,54));
            fill(dc,rect,c,12);
            label(dc,rect,text,medium,primary?mint:fg);
        };
        wchar_t mode[32];swprintf(mode,32,L"%ls   ▾",modesUI[profile]);
        button(QUALITY,{w-px(119),px(7),w-px(14),px(38)},mode,true);
        auto section=[&](int x,int len)->RECT{return {x,a+px(12),x+px(len),a+px(46)};};
        button(LENS,section(px(14),80),front?L10n(L"切至后置",L"Use rear"):L10n(L"切至前置",L"Use front"));
        button(FOCUS,section(px(102),65),focusOK?L10n(L"已请求",L"Sent"):L10n(L"对焦",L"Focus"));
        auto stepper=[&](int left,int minus,int plus,LPCWSTR text){
            fill(dc,section(left,151),RGB(25,32,41),12);
            button(minus,section(left,32),L"−");
            label(dc,section(left+px(32),87),text,normal,fg);
            button(plus,section(left+px(119),32),L"＋");
        };
        label(dc,section(px(184),151),L10n(L"4∶3 原比例",L"Native 4∶3"),normal,mint);
        wchar_t value[48];swprintf(value,48,L10n(L"曝光 %+ld",L"EV %+ld"),exposure);
        stepper(px(347),DARKER,LIGHTER,value);
        button(PAUSE,section(w-px(156),67),paused?L10n(L"继续",L"Resume"):L10n(L"暂停",L"Pause"));
        button(FULL,section(w-px(81),67),L10n(L"全屏",L"Full"));
    }
    if(online!=1)label(dc,r,messages[online],brand,dim);
}
static void layout(){
    RECT r;GetClientRect(window,&r);
    int top=fullscreen?0:px(45),bottom=fullscreen?0:px(58);
    int w=r.right,h=r.bottom-top-bottom;if(w<=0||h<=0)return;
    Mode m=previewMode();
    int vw=w,vh=w*m.h/m.w;if(vh>h){vh=h;vw=h*m.w/m.h;}
    SetWindowPos(video,nullptr,(w-vw)/2,top+(h-vh)/2,vw,vh,SWP_NOZORDER|SWP_NOACTIVATE);
    InvalidateRect(window,nullptr,FALSE);
}
static void toggleFull(){
    fullscreen=!fullscreen;
    if(fullscreen){
        GetWindowRect(window,&restored);
        MONITORINFO info={sizeof(info)};GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&info);
        RECT r=info.rcMonitor;
        SetWindowLongPtrW(window,GWL_STYLE,WS_VISIBLE|WS_POPUP|WS_CLIPCHILDREN);
        SetWindowPos(window,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED|SWP_NOACTIVATE);
    }else{
        SetWindowLongPtrW(window,GWL_STYLE,WS_VISIBLE|WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN);
        SetWindowPos(window,nullptr,restored.left,restored.top,restored.right-restored.left,
            restored.bottom-restored.top,SWP_FRAMECHANGED|SWP_NOZORDER|SWP_NOACTIVATE);
    }
    layout();
}
static void act(int id){
    if(id==FULL){toggleFull();return;}
    if(id==QUALITY){
        HMENU menu=CreatePopupMenu();
        for(int i=0;i<3;i++)AppendMenuW(menu,MF_STRING|(profile==i?MF_CHECKED:0),i+1,modesUI[i]);
        POINT pt={buttons[id].right,buttons[id].bottom};
        ClientToScreen(window,&pt);
        int pick=TrackPopupMenu(menu,TPM_RIGHTALIGN|TPM_RETURNCMD,pt.x,pt.y,0,window,nullptr);
        DestroyMenu(menu);
        if(pick&&profile!=pick-1){profile=pick-1;InterlockedIncrement(&revision);}
    }else if(id==PAUSE){paused=!paused;InterlockedIncrement(&revision);}
    else if(online==1){
        InterlockedExchange(&command,id);SetEvent(actions);
    }
    InvalidateRect(window,nullptr,FALSE);
}
static int hit(LPARAM l){
    if(fullscreen)return 0;
    POINT p={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    for(int i=1;i<=FULL;i++)if(PtInRect(&buttons[i],p))return i;
    return 0;
}
static LRESULT CALLBACK events(HWND h,UINT msg,WPARAM w,LPARAM l){
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;HDC dc=BeginPaint(h,&ps);
        RECT r;GetClientRect(h,&r);
        if(r.right>0&&r.bottom>0){
            HDC mem=CreateCompatibleDC(dc);
            HBITMAP bitmap=CreateCompatibleBitmap(dc,r.right,r.bottom);
            auto old=SelectObject(mem,bitmap);
            chrome(h,mem,r);BitBlt(dc,0,0,r.right,r.bottom,mem,0,0,SRCCOPY);
            SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);
        }
        EndPaint(h,&ps);return 0;
    }
    case WM_GETMINMAXINFO:{
        auto m=(MINMAXINFO*)l;m->ptMinTrackSize={px(714),px(470)};return 0;
    }
    case WM_SIZE:if(video&&w!=SIZE_MINIMIZED)layout();return 0;
    case WM_DPICHANGED:{
        dpi=HIWORD(w);fontSet();RECT r=*(RECT*)l;
        SetWindowPos(h,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_LBUTTONDOWN:{
        int id=hit(l);
        if(id)act(id);
        else if(!fullscreen&&GET_Y_LPARAM(l)<px(45)){detail=!detail;InvalidateRect(h,nullptr,FALSE);}
        return 0;
    }
    case WM_LBUTTONDBLCLK:if(!hit(l))act(FULL);return 0;
    case WM_MOUSEMOVE:{
        int id=hit(l);
        if(id!=hover){
            hover=id;InvalidateRect(h,nullptr,FALSE);
            TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,h,0};TrackMouseEvent(&track);
        }
        if(id)SetCursor(LoadCursorW(nullptr,IDC_HAND));return 0;
    }
    case WM_MOUSELEAVE:hover=0;InvalidateRect(h,nullptr,FALSE);return 0;
    case WM_KEYDOWN:
        if(l&(1L<<30))return 0;
        switch(w){
        case VK_ESCAPE:if(fullscreen)toggleFull();break;
        case VK_F11:toggleFull();break;
        case VK_F8:detail=!detail;InvalidateRect(h,nullptr,FALSE);break;
        case VK_SPACE:act(PAUSE);break;
        case 'F':act(FOCUS);break;
        case 'C':act(LENS);break;
        case VK_UP:act(LIGHTER);break;
        case VK_DOWN:act(DARKER);break;
        }
        return 0;
    case WM_TIMER:KillTimer(h,1);focusOK=0;InvalidateRect(h,nullptr,FALSE);return 0;
    case UPDATE:
        if(!hidden&&!closing){
            bool live=online==1;
            if((!!IsWindowVisible(video))!=live)ShowWindow(video,live?SW_SHOWNOACTIVATE:SW_HIDE);
            if(focusOK)SetTimer(h,1,1200,nullptr);
            InvalidateRect(h,nullptr,FALSE);
        }
        return 0;
    case WM_CLOSE:
        closing=1;SetEvent(stopEvent);
        ShowWindow(h,SW_HIDE);return 0;
    case ENDED:DestroyWindow(h);PostQuitMessage((int)w);return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
static LRESULT CALLBACK canvas(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_LBUTTONDBLCLK){toggleFull();return 0;}
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_KEYDOWN)return SendMessageW(window,msg,w,l);
    return DefWindowProcW(h,msg,w,l);
}
static bool makeWindow(){
    WNDCLASSW wc={};wc.style=CS_DBLCLKS;
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.lpfnWndProc=events;wc.lpszClassName=L"AirLensPreview";
    if(!RegisterClassW(&wc))return false;
    wc.lpfnWndProc=canvas;wc.lpszClassName=L"AirLensSurface";
    if(!RegisterClassW(&wc))return false;
    dpi=GetDpiForSystem();fontSet();
    RECT work;SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    int w=(work.right-work.left)*38/100;
    if(w<px(760))w=px(760);if(w>px(1000))w=px(1000);
    int height=(w-GetSystemMetrics(SM_CXSIZEFRAME)*2)*previewMode().h/previewMode().w+px(103)+GetSystemMetrics(SM_CYCAPTION)+2*GetSystemMetrics(SM_CYSIZEFRAME);
    if(height>work.bottom-work.top-px(30))height=work.bottom-work.top-px(30);
    window=CreateWindowW(L"AirLensPreview",L10n(L"AirLens  ·  低延迟预览",L"AirLens  ·  Low-latency preview"),WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        work.right-w-px(18),work.bottom-height-px(16),w,height,nullptr,nullptr,wc.hInstance,nullptr);
    if(!window)return false;
    BOOL dark=TRUE;DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
    video=CreateWindowW(L"AirLensSurface",L"",WS_CHILD,0,0,w,height,window,nullptr,wc.hInstance,nullptr);
    if(!video)return false;
    layout();
    if(!hidden){
        controlsThread=CreateThread(nullptr,0,controlWork,nullptr,0,nullptr);
        ShowWindow(window,SW_SHOWNOACTIVATE);UpdateWindow(window);
    }
    return true;
}
