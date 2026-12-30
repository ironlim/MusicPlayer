#pragma once
#include "UIContext.h"
#include <imgui.h>

namespace Audio {
    class LyricsCard {
    public:
        void Render(const UIContext& ctx, ImVec2 size);
    };
}