// Build-time only. Rasterize the exact resources used by the portable panel
// at 8x, then area-filter the alpha masks at each Windows display scale.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d2d1_3.h>
#include <wincodec.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <cstdio>
#include <filesystem>

using Microsoft::WRL::ComPtr;
#define CHECK(call) do { HRESULT hr=(call); if (FAILED(hr)) { \
    std::fprintf(stderr,"Icon generation failed at %d: %08lx\n",__LINE__,hr); return 1; } } while (0)

static int writeIcon(IWICImagingFactory* wic,IWICBitmap* bitmap,UINT size,const std::filesystem::path& path) {
    ComPtr<IWICBitmapScaler> scaled;
    CHECK(wic->CreateBitmapScaler(&scaled));
    CHECK(scaled->Initialize(bitmap,size,size,WICBitmapInterpolationModeFant));
    ComPtr<IWICStream> output;
    CHECK(wic->CreateStream(&output));
    CHECK(output->InitializeFromFilename(path.c_str(),GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> encoder;
    CHECK(wic->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));
    CHECK(encoder->Initialize(output.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;
    CHECK(encoder->CreateNewFrame(&frame,nullptr));
    CHECK(frame->Initialize(nullptr));
    CHECK(frame->WriteSource(scaled.Get(),nullptr));
    CHECK(frame->Commit());
    CHECK(encoder->Commit());
    return 0;
}

int wmain(int argc,wchar_t** argv) {
    if (argc!=2) return 1;
    std::filesystem::create_directories(argv[1]);
    CHECK(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    ComPtr<IWICImagingFactory> wic;
    CHECK(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)));
    ComPtr<ID3D11Device> d3d;
    CHECK(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,0,D3D11_SDK_VERSION,&d3d,nullptr,nullptr));
    ComPtr<IDXGIDevice> dxgi;
    CHECK(d3d.As(&dxgi));
    ComPtr<ID2D1DeviceContext> context;
    ComPtr<ID2D1Device> device;
    CHECK(D2D1CreateDevice(dxgi.Get(),nullptr,&device));
    CHECK(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&context));
    ComPtr<ID2D1DeviceContext5> dc;
    CHECK(context.As(&dc));
    constexpr UINT size=224;
    const auto pixels=D2D1::SizeU(size,size);
    auto format=D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED);
    ComPtr<ID2D1Bitmap1> target,readback;
    CHECK(dc->CreateBitmap(pixels,nullptr,0,D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,format),&target));
    CHECK(dc->CreateBitmap(pixels,nullptr,0,D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,format),&readback));
    for (int id=0;id<=16;++id) {
        if (id==2 || id==3) continue;
        auto res=FindResourceW(nullptr,MAKEINTRESOURCEW(102+id),RT_RCDATA);
        if (!res) return 1;
        auto data=static_cast<BYTE*>(LockResource(LoadResource(nullptr,res)));
        ComPtr<IStream> input;
        input.Attach(SHCreateMemStream(data,SizeofResource(nullptr,res)));
        ComPtr<ID2D1SvgDocument> svg;
        CHECK(dc->CreateSvgDocument(input.Get(),{100,100},&svg));
        if (id==10) {
            ComPtr<ID2D1SvgElement> root;
            svg->GetRoot(&root);
            CHECK(root->SetAttributeValue(L"stroke",D2D1_SVG_ATTRIBUTE_STRING_TYPE_SVG,L"black"));
        }
        dc->SetTarget(target.Get());
        dc->SetTransform(D2D1::Matrix3x2F::Scale(size/100.f,size/100.f));
        dc->BeginDraw();
        dc->Clear(D2D1::ColorF(0,0.f));
        dc->DrawSvgDocument(svg.Get());
        CHECK(dc->EndDraw());
        dc->SetTarget(nullptr);
        CHECK(readback->CopyFromBitmap(nullptr,target.Get(),nullptr));
        D2D1_MAPPED_RECT map{};
        CHECK(readback->Map(D2D1_MAP_OPTIONS_READ,&map));
        ComPtr<IWICBitmap> bitmap;
        CHECK(wic->CreateBitmapFromMemory(size,size,GUID_WICPixelFormat32bppPBGRA,
            map.pitch,map.pitch*size,map.bits,&bitmap));
        CHECK(readback->Unmap());
        for (int scale:{100,125,150,200,400}) {
            auto suffix=scale==100?L".png":L".scale-"+std::to_wstring(scale)+L".png";
            auto path=std::filesystem::path(argv[1])/(std::to_wstring(id)+suffix);
            if (writeIcon(wic.Get(),bitmap.Get(),28*scale/100,path)) return 1;
        }
    }
}
