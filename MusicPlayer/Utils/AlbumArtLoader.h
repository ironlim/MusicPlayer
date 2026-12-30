#pragma once
#include <d3d11.h>
#include <vector>
#include <string>      
#include <cstdint>
#include <wincodec.h>
#include <imgui.h>

namespace Audio {
    class AlbumArtLoader {
    public:
        static ID3D11ShaderResourceView* CreateTextureFromMemory(ID3D11Device* device, const std::vector<uint8_t>& imageData, UINT maxDimension = 0);
        static void ReleaseTexture(ID3D11ShaderResourceView*& srv);
        static std::vector<uint8_t> OptimizeAndResizeImage(const std::wstring& imagePath, UINT maxDimension = 800);
        static ID3D11ShaderResourceView* CreateTextureFromResourceIcon(ID3D11Device* device, int resourceId, int size = 40);
        static ImVec4 ExtractDominantColor(const std::vector<uint8_t>& imageData);
    };
}