#pragma once
#include "UIContext.h"

namespace Audio {
    class DspStudioWindow {
    public:
        void Render(const UIContext& ctx);
    };
}