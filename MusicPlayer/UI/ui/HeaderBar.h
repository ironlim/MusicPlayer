#pragma once
#include "UIContext.h"

namespace Audio {
    class HeaderBar {
    public:
        void Render(const UIContext& ctx);
    private:
        void RenderLogo(const UIContext& ctx, float size);
    };
}