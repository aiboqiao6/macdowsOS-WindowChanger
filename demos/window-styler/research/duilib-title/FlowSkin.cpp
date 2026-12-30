// Standalone x86 test for the public XML builder and layout methods of DuiLib_ext.
// This process owns all test objects. No private offsets or application callbacks.
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using P = void*;
static HMODULE library;
template<class F> F method(const char* symbol) {
    auto value = GetProcAddress(library, symbol);
    if (!value) { std::printf("missing %s\n", symbol); std::exit(3); }
    return reinterpret_cast<F>(value);
}
#define MEMBER(type, name, symbol, ...) auto name = method<type(__thiscall*)(P, __VA_ARGS__)>(symbol)
#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); return 1; } } while (false)
int wmain(int argc, wchar_t** argv) {
    setbuf(stdout, nullptr);
    CHECK(argc>=3 && sizeof(void*)==4);
    library = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    CHECK(library);
    MEMBER(void, builderInit, "??0CDialogBuilder@DuiLib@@QAE@XZ");
    MEMBER(void, builderEnd, "??1CDialogBuilder@DuiLib@@QAE@XZ");
    MEMBER(P, markup, "?GetMarkup@CDialogBuilder@DuiLib@@QAEPAVCMarkup@2@XZ");
    MEMBER(bool, load, "?Load@CMarkup@DuiLib@@QAE_NPB_W@Z", LPCWSTR);
    MEMBER(P, create, "?Create@CDialogBuilder@DuiLib@@QAEPAVCControlUI@2@PAVIDialogBuilderCallback@2@PAVCPaintManagerUI@2@PAV32@@Z", P,P,P);
    MEMBER(void, managerInit, "??0CPaintManagerUI@DuiLib@@QAE@XZ");
    MEMBER(void, managerEnd, "??1CPaintManagerUI@DuiLib@@QAE@XZ");
    MEMBER(void, init, "?Init@CPaintManagerUI@DuiLib@@QAEXPAUHWND__@@@Z", HWND);
    MEMBER(bool, attach, "?AttachDialog@CPaintManagerUI@DuiLib@@QAE_NPAVCControlUI@2@@Z", P);
    MEMBER(P, find, "?FindControl@CPaintManagerUI@DuiLib@@QBEPAVCControlUI@2@PB_W@Z", LPCWSTR);
    MEMBER(P, parent, "?GetParent@CControlUI@DuiLib@@UBEPAV12@XZ");
    MEMBER(bool, enabled, "?IsEnabled@CControlUI@DuiLib@@UBE_NXZ");
    MEMBER(bool, visible, "?IsVisible@CControlUI@DuiLib@@UBE_NXZ");
    MEMBER(void, show, "?SetVisible@CControlUI@DuiLib@@UAEX_N@Z", bool);
    MEMBER(const RECT&, bounds, "?GetPos@CControlUI@DuiLib@@UBEABUtagRECT@@XZ");
    MEMBER(DWORD, color, "?GetTextColor@CLabelUI@DuiLib@@QBEKXZ");
    MEMBER(UINT, textStyle, "?GetTextStyle@CLabelUI@DuiLib@@QBEIXZ");
    MEMBER(void, arrange, "?SetPos@CHorizontalLayoutUI@DuiLib@@UAEXUtagRECT@@@Z", RECT);
    method<void(__cdecl*)(HINSTANCE)>("?SetInstance@CPaintManagerUI@DuiLib@@SAXPAUHINSTANCE__@@@Z")(GetModuleHandleW(nullptr));
    MEMBER(void, paintImage, "?DoPaint@CControlUI@DuiLib@@UAEXPAUHDC__@@ABUtagRECT@@@Z", HDC, const RECT&);
    auto setPath = method<void(__cdecl*)(LPCWSTR)>("?SetResourcePath@CPaintManagerUI@DuiLib@@SAXPB_W@Z");
    for (int arg=2;arg<argc;arg++) {
        const std::filesystem::path file(argv[arg]);
        auto directory = std::filesystem::absolute(file).parent_path().wstring() + L"\\";
        setPath(directory.c_str());
        std::printf("xml=%ls ", file.filename().c_str());
        std::ifstream input(file,std::ios::binary);
        std::string utf8((std::istreambuf_iterator<char>(input)),{});
        CHECK(!utf8.empty());
        std::wstring xml(utf8.size(),0);
        CHECK(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),xml.data(),int(xml.size())));
        auto h = CreateWindowExW(0,L"STATIC",L"XML test",WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        CHECK(h);
        // Opaque placement storage belongs to this short-lived test only.
        alignas(16) unsigned char manager[65536]{}, builder[8192]{};
        managerInit(manager);
        init(manager,h);
        builderInit(builder);
        CHECK(load(markup(builder),xml.c_str()));
        auto row = create(builder,nullptr,manager,nullptr);
        CHECK(row && attach(manager,row));
        const wchar_t* ids[]{L"closebtn",L"minbtn",L"maxbtn",L"restorebtn"};
        std::ifstream roles(file.wstring() + L".roles");
        std::wstring names[4];
        if (roles) for (int i = 0; i < 4; ++i) {
            std::string id;
            CHECK(std::getline(roles, id));
            names[i].assign(id.begin(), id.end());
            ids[i] = names[i].c_str();
        }
        const DWORD colors[]{0xffff5f57,0xffffbd2e,0xff28c840,0xff28c840};
        P keys[4]{};
        for (int i=0;i<4;i++) {
            if (!*ids[i]) continue;
            keys[i]=find(manager,ids[i]);
            if (roles) CHECK(keys[i]);
            if (!keys[i]) continue;
            auto group=parent(keys[i]);
            CHECK(group==row || (group && parent(group) && parent(parent(group))==row));
            std::printf("%d:%08lx/%x ",i,color(keys[i]),textStyle(keys[i]));
            CHECK(color(keys[i])==colors[i] && (textStyle(keys[i]) & (DT_CENTER|DT_VCENTER))==(DT_CENTER|DT_VCENTER));
        }
        P back=find(manager,L"lastpage");
        if (back) CHECK(!keys[0] && keys[1] && !visible(keys[1]));
        else CHECK(keys[0] && visible(keys[0]));
        for(int turn=0; turn<3; turn++){
            if (turn) {
                show(row,false);
                CHECK(!visible(row));
                show(row,true);
                CHECK(visible(row));
            }
            if (back) show(keys[1],turn==1);
            if (keys[2] && keys[3]) {
                show(keys[2],turn!=1);
                show(keys[3],turn==1);
            }
            RECT client{};
            CHECK(GetClientRect(h,&client));
            arrange(row,client);
            int count=0;
            LONG next=bounds(row).left + 8;
            for(auto key:keys) if(key && visible(key)){
                RECT r=bounds(key);
                CHECK(!IsRectEmpty(&r) && r.left==next && r.right-r.left==20);
                if (!turn) {
                    HDC dc = CreateCompatibleDC(nullptr);
                    BITMAPINFO bitmap{};
                    bitmap.bmiHeader = {sizeof(BITMAPINFOHEADER),20,-140,1,32,BI_RGB};
                    DWORD* pixels{};
                    auto dib = CreateDIBSection(dc,&bitmap,DIB_RGB_COLORS,reinterpret_cast<void**>(&pixels),nullptr,0);
                    CHECK(dc && dib);
                    auto prior = SelectObject(dc,dib);
                    SetViewportOrgEx(dc,-r.left,-r.top,nullptr);
                    paintImage(key,dc,r);
                    GdiFlush();
                    int solid = 0, left=20, right=-1, top=140, bottom=-1;
                    for(int y=0;y<140;++y) for(int x=0;x<20;++x) {
                        if ((pixels[y*20+x]&0xffffff) != (color(key)&0xffffff)) continue;
                        ++solid;
                        if(x<left) left=x;
                        if(x>right) right=x;
                        if(y<top) top=y;
                        if(y>bottom) bottom=y;
                    }
                    SelectObject(dc,prior);
                    DeleteObject(dib);
                    DeleteDC(dc);
                    std::printf("ink=%d [%d,%d %d,%d] ",solid,left,top,right,bottom);
                    CHECK(solid>=80 && solid<=130 && left+right==19 && right-left>=9 && bottom-top>=9);
                }
                next=r.right;
                ++count;
            }
            std::printf("visible=%d ",count);
            if (back) {
                CHECK(count==(turn==1) && enabled(back) && visible(back));
                CHECK(!IsRectEmpty(&bounds(back)) && bounds(back).left>=next);
            }
            if (keys[2]) {
                CHECK(count==3 && keys[3] && visible(keys[2]) != visible(keys[3]));
                P menu=find(manager,L"menu");
                CHECK(menu && visible(menu) && enabled(menu));
                const auto rect=bounds(menu);
                CHECK(rect.left>=next && rect.right<=client.right && !IsRectEmpty(&rect));
            }
        }
        builderEnd(builder);
        managerEnd(manager);
        DestroyWindow(h);
        std::puts("ok");
    }
}

