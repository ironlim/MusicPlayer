#pragma once
#include "UIContext.h"

namespace Audio {
    class ModalsManager {
    public:
        void Render(const UIContext& ctx);
    private:
        void RenderSleepTimerModal(const UIContext& ctx);
        void RenderPropertiesModal(const UIContext& ctx);
        void RenderRealFileModals(const UIContext& ctx);
        void RenderConverterModal(const UIContext& ctx);
        void RenderAiSeparatorModal(const UIContext& ctx);
        void RenderNetworkStreamModal(const UIContext& ctx);
        void RenderPresetRadioPickerModal(const UIContext& ctx);
        void RenderAddCustomStreamModal(const UIContext& ctx);
        void RenderLiveDvrModal(const UIContext& ctx);
        void RenderBatchTagEditorModal(const UIContext& ctx);
        void RenderTabColorModal(const UIContext& ctx);
        void RenderAboutModal(const UIContext& ctx);
        void RenderTagEditorModal(const UIContext& ctx);
        void RenderSettingsModal(const UIContext& ctx);
    };
}