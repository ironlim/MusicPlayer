#include "AlbumArtLoader.h"
#include <string>
#include <algorithm>
#include <vector>
#include <wrl/client.h>

namespace Audio {

    using Microsoft::WRL::ComPtr;

    ID3D11ShaderResourceView* AlbumArtLoader::CreateTextureFromMemory(ID3D11Device* device, const std::vector<uint8_t>& imageData, UINT maxDimension) {
        if (!device || imageData.empty()) return nullptr;

        ComPtr<IWICImagingFactory> pFactory;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFactory));
        if (FAILED(hr)) return nullptr;

        ComPtr<IWICStream> pStream;
        hr = pFactory->CreateStream(&pStream);
        if (FAILED(hr)) return nullptr;

        hr = pStream->InitializeFromMemory(const_cast<uint8_t*>(imageData.data()), static_cast<DWORD>(imageData.size()));
        if (FAILED(hr)) return nullptr;

        ComPtr<IWICBitmapDecoder> pDecoder;
        hr = pFactory->CreateDecoderFromStream(pStream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &pDecoder);
        if (FAILED(hr)) return nullptr;

        ComPtr<IWICBitmapFrameDecode> pFrame;
        hr = pDecoder->GetFrame(0, &pFrame);
        if (FAILED(hr)) return nullptr;

        ComPtr<IWICBitmapSource> pSource = pFrame;
        if (maxDimension > 0) {
            UINT origW = 0, origH = 0;
            pFrame->GetSize(&origW, &origH);
            if (origW > maxDimension || origH > maxDimension) {
                UINT targetW = origW, targetH = origH;
                if (origW >= origH) {
                    targetH = (std::max)(1u, static_cast<UINT>(static_cast<float>(origH) * static_cast<float>(maxDimension) / static_cast<float>(origW)));
                    targetW = maxDimension;
                }
                else {
                    targetW = (std::max)(1u, static_cast<UINT>(static_cast<float>(origW) * static_cast<float>(maxDimension) / static_cast<float>(origH)));
                    targetH = maxDimension;
                }
                ComPtr<IWICBitmapScaler> pScaler;
                if (SUCCEEDED(pFactory->CreateBitmapScaler(&pScaler)) &&
                    SUCCEEDED(pScaler->Initialize(pFrame.Get(), targetW, targetH, WICBitmapInterpolationModeFant))) {
                    pSource = pScaler;
                }
            }
        }

        ComPtr<IWICFormatConverter> pConverter;
        hr = pFactory->CreateFormatConverter(&pConverter);
        if (FAILED(hr)) return nullptr;

        hr = pConverter->Initialize(
            pSource.Get(),
            GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom
        );
        if (FAILED(hr)) return nullptr;

        UINT width = 0, height = 0;
        pConverter->GetSize(&width, &height);
        if (width == 0 || height == 0) return nullptr;

        UINT rowPitch = width * 4;
        UINT bufferSize = rowPitch * height;
        std::vector<uint8_t> pixelBuffer(bufferSize);

        hr = pConverter->CopyPixels(nullptr, rowPitch, bufferSize, pixelBuffer.data());
        if (FAILED(hr)) return nullptr;

        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA initData = {};
        initData.pSysMem = pixelBuffer.data();
        initData.SysMemPitch = rowPitch;

        ComPtr<ID3D11Texture2D> pTexture;
        hr = device->CreateTexture2D(&desc, &initData, &pTexture);
        if (FAILED(hr)) return nullptr;

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.Format = desc.Format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;

        ID3D11ShaderResourceView* srv = nullptr;
        hr = device->CreateShaderResourceView(pTexture.Get(), &srvDesc, &srv);
        return SUCCEEDED(hr) ? srv : nullptr;
    }

    void AlbumArtLoader::ReleaseTexture(ID3D11ShaderResourceView*& srv) {
        if (srv) {
            srv->Release();
            srv = nullptr;
        }
    }

    std::vector<uint8_t> AlbumArtLoader::OptimizeAndResizeImage(const std::wstring& imagePath, UINT maxDimension) {
        IWICImagingFactory* pFactory = nullptr;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFactory));
        if (FAILED(hr)) return {};

        IWICBitmapDecoder* pDecoder = nullptr;
        hr = pFactory->CreateDecoderFromFilename(imagePath.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &pDecoder);
        if (FAILED(hr)) { pFactory->Release(); return {}; }

        IWICBitmapFrameDecode* pFrame = nullptr;
        hr = pDecoder->GetFrame(0, &pFrame);
        if (FAILED(hr)) { pDecoder->Release(); pFactory->Release(); return {}; }

        UINT origW = 0, origH = 0;
        pFrame->GetSize(&origW, &origH);
        if (origW == 0 || origH == 0) { pFrame->Release(); pDecoder->Release(); pFactory->Release(); return {}; }

        UINT targetW = origW;
        UINT targetH = origH;
        if (targetW > maxDimension || targetH > maxDimension) {
            if (targetW >= targetH) {
                targetH = static_cast<UINT>(static_cast<float>(origH) * static_cast<float>(maxDimension) / static_cast<float>(origW));
                targetW = maxDimension;
            }
            else {
                targetW = static_cast<UINT>(static_cast<float>(origW) * static_cast<float>(maxDimension) / static_cast<float>(origH));
                targetH = maxDimension;
            }
        }
        if (targetW < 1) targetW = 1;
        if (targetH < 1) targetH = 1;

        IWICBitmapScaler* pScaler = nullptr;
        hr = pFactory->CreateBitmapScaler(&pScaler);
        if (FAILED(hr)) { pFrame->Release(); pDecoder->Release(); pFactory->Release(); return {}; }

        hr = pScaler->Initialize(pFrame, targetW, targetH, WICBitmapInterpolationModeFant);
        if (FAILED(hr)) { pScaler->Release(); pFrame->Release(); pDecoder->Release(); pFactory->Release(); return {}; }

        IStream* pMemStream = nullptr;
        hr = CreateStreamOnHGlobal(nullptr, TRUE, &pMemStream);
        if (FAILED(hr)) { pScaler->Release(); pFrame->Release(); pDecoder->Release(); pFactory->Release(); return {}; }

        IWICBitmapEncoder* pEncoder = nullptr;
        hr = pFactory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &pEncoder);
        if (FAILED(hr)) { pMemStream->Release(); pScaler->Release(); pFrame->Release(); pDecoder->Release(); pFactory->Release(); return {}; }

        hr = pEncoder->Initialize(pMemStream, WICBitmapEncoderNoCache);
        if (FAILED(hr)) { pEncoder->Release(); pMemStream->Release(); pScaler->Release(); pFrame->Release(); pDecoder->Release(); pFactory->Release(); return {}; }

        IWICBitmapFrameEncode* pOutFrame = nullptr;
        IPropertyBag2* pPropertyBag = nullptr;
        hr = pEncoder->CreateNewFrame(&pOutFrame, &pPropertyBag);
        if (FAILED(hr)) { pEncoder->Release(); pMemStream->Release(); pScaler->Release(); pFrame->Release(); pDecoder->Release(); pFactory->Release(); return {}; }

        PROPBAG2 opt = { 0 };
        opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT val;
        VariantInit(&val);
        val.vt = VT_R4;
        val.fltVal = 0.88f;
        pPropertyBag->Write(1, &opt, &val);

        hr = pOutFrame->Initialize(pPropertyBag);
        pPropertyBag->Release();
        if (FAILED(hr)) { pOutFrame->Release(); pEncoder->Release(); pMemStream->Release(); pScaler->Release(); pFrame->Release(); pDecoder->Release(); pFactory->Release(); return {}; }

        pOutFrame->SetSize(targetW, targetH);
        pOutFrame->WriteSource(pScaler, nullptr);
        pOutFrame->Commit();
        pEncoder->Commit();

        STATSTG stat;
        pMemStream->Stat(&stat, STATFLAG_NONAME);
        ULONG streamSize = static_cast<ULONG>(stat.cbSize.QuadPart);
        std::vector<uint8_t> resultBytes(streamSize);

        LARGE_INTEGER zero = { 0 };
        pMemStream->Seek(zero, STREAM_SEEK_SET, nullptr);
        ULONG bytesRead = 0;
        pMemStream->Read(resultBytes.data(), streamSize, &bytesRead);

        pOutFrame->Release();
        pEncoder->Release();
        pMemStream->Release();
        pScaler->Release();
        pFrame->Release();
        pDecoder->Release();
        pFactory->Release();

        return resultBytes;
    }

    ID3D11ShaderResourceView* AlbumArtLoader::CreateTextureFromResourceIcon(ID3D11Device* device, int resourceId, int size) {
        if (!device) return nullptr;

        HICON hIcon = (HICON)LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(resourceId), IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
        if (!hIcon) {
            hIcon = (HICON)LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(108), IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
        }
        if (!hIcon) return nullptr;

        ICONINFO ii = { 0 };
        if (!GetIconInfo(hIcon, &ii)) {
            DestroyIcon(hIcon);
            return nullptr;
        }

        HDC hdcScreen = GetDC(nullptr);
        HDC hdcMem = CreateCompatibleDC(hdcScreen);

        BITMAPINFO bmi = { 0 };
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = size;
        bmi.bmiHeader.biHeight = -size;  
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        std::vector<uint32_t> pixels(size * size, 0);
        GetDIBits(hdcMem, ii.hbmColor, 0, size, pixels.data(), &bmi, DIB_RGB_COLORS);

        bool hasAlpha = false;
        for (uint32_t p : pixels) {
            if ((p >> 24) != 0) { hasAlpha = true; break; }
        }
        if (!hasAlpha && ii.hbmMask) {
            std::vector<uint32_t> maskPixels(size * size, 0);
            GetDIBits(hdcMem, ii.hbmMask, 0, size, maskPixels.data(), &bmi, DIB_RGB_COLORS);
            for (int i = 0; i < size * size; ++i) {
                if ((maskPixels[i] & 0xFFFFFF) == 0) {
                    pixels[i] |= 0xFF000000;
                }
                else {
                    pixels[i] = 0;
                }
            }
        }

        DeleteDC(hdcMem);
        ReleaseDC(nullptr, hdcScreen);
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
        if (ii.hbmMask) DeleteObject(ii.hbmMask);
        DestroyIcon(hIcon);

        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = size;
        desc.Height = size;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA initData = {};
        initData.pSysMem = pixels.data();
        initData.SysMemPitch = size * 4;

        ID3D11Texture2D* pTexture = nullptr;
        HRESULT hr = device->CreateTexture2D(&desc, &initData, &pTexture);
        if (FAILED(hr)) return nullptr;

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
        srvDesc.Format = desc.Format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;

        ID3D11ShaderResourceView* srv = nullptr;
        hr = device->CreateShaderResourceView(pTexture, &srvDesc, &srv);
        pTexture->Release();

        return SUCCEEDED(hr) ? srv : nullptr;
    }

    ImVec4 AlbumArtLoader::ExtractDominantColor(const std::vector<uint8_t>& imageData) {
        if (imageData.empty()) return ImVec4(0.0f, 0.70f, 1.0f, 1.0f);

        ComPtr<IWICImagingFactory> pFactory;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pFactory)))) {
            return ImVec4(0.0f, 0.70f, 1.0f, 1.0f);
        }

        ComPtr<IWICStream> pStream;
        if (FAILED(pFactory->CreateStream(&pStream))) return ImVec4(0.0f, 0.70f, 1.0f, 1.0f);
        pStream->InitializeFromMemory(const_cast<uint8_t*>(imageData.data()), static_cast<DWORD>(imageData.size()));

        ComPtr<IWICBitmapDecoder> pDecoder;
        if (FAILED(pFactory->CreateDecoderFromStream(pStream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &pDecoder))) {
            return ImVec4(0.0f, 0.70f, 1.0f, 1.0f);
        }

        ComPtr<IWICBitmapFrameDecode> pFrame;
        if (FAILED(pDecoder->GetFrame(0, &pFrame))) return ImVec4(0.0f, 0.70f, 1.0f, 1.0f);

        ComPtr<IWICFormatConverter> pConverter;
        if (FAILED(pFactory->CreateFormatConverter(&pConverter))) return ImVec4(0.0f, 0.70f, 1.0f, 1.0f);

        pConverter->Initialize(pFrame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);

        UINT width = 0, height = 0;
        pConverter->GetSize(&width, &height);
        if (width == 0 || height == 0) return ImVec4(0.0f, 0.70f, 1.0f, 1.0f);

        UINT bufferSize = width * height * 4;
        std::vector<uint8_t> pixels(bufferSize);
        pConverter->CopyPixels(nullptr, width * 4, bufferSize, pixels.data());

        float rSum = 0, gSum = 0, bSum = 0;
        float maxWeight = 0;
        float bestR = 0, bestG = 0, bestB = 0;
        size_t numPixels = width * height;
        size_t step = (numPixels > 1000) ? (numPixels / 1000) : 1;
        size_t sampled = 0;

        for (size_t i = 0; i < numPixels; i += step) {
            float r = pixels[i * 4 + 0] / 255.0f;
            float g = pixels[i * 4 + 1] / 255.0f;
            float b = pixels[i * 4 + 2] / 255.0f;
            float a = pixels[i * 4 + 3] / 255.0f;
            if (a < 0.5f) continue;

            float maxC = (std::max)({ r, g, b });
            float minC = (std::min)({ r, g, b });
            float sat = (maxC > 0.001f) ? ((maxC - minC) / maxC) : 0.0f;
            float brightness = maxC;

            float weight = sat * (0.35f + 0.65f * brightness);
            if (weight > maxWeight && brightness > 0.25f && brightness < 0.95f) {
                maxWeight = weight;
                bestR = r; bestG = g; bestB = b;
            }
            rSum += r; gSum += g; bSum += b;
            sampled++;
        }

        if (maxWeight > 0.18f) {
            return ImVec4(bestR, bestG, bestB, 1.0f);
        }
        if (sampled > 0) {
            return ImVec4(rSum / sampled, gSum / sampled, bSum / sampled, 1.0f);
        }
        return ImVec4(0.0f, 0.70f, 1.0f, 1.0f);
    }
}