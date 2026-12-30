#pragma once
#include "UIContext.h"

namespace Audio {
    class PlayerCard {
    public:
        void Render(const UIContext& ctx);
    private:
        void RenderWaveformSeeker(const UIContext& ctx);
    };
}