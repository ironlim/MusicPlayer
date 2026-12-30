import os
import uuid

# 配置路径
UI_DIR = os.path.join("UI", "ui")
VCXPROJ_FILE = "MusicPlayer.vcxproj"
FILTERS_FILE = "MusicPlayer.vcxproj.filters"

# 规划好的组件列表
COMPONENTS = [
    "HeaderBar", "PlayerCard", "SpectrumCard", "LyricsCard",
    "LibraryView", "MiniPlayerView", "FullscreenView",
    "DspStudioWindow", "CloudDownloaderModal", "ModalsManager"
]

def create_files():
    os.makedirs(UI_DIR, exist_ok=True)

    # 1. 创建上下文结构体 UIContext.h
    context_path = os.path.join(UI_DIR, "UIContext.h")
    if not os.path.exists(context_path):
        with open(context_path, "w", encoding="utf-8") as f:
            f.write("""#pragma once
#include <windows.h>
#include <d3d11.h>

namespace Audio {
    class AudioEngine;
    class FFmpegDecoder;
    class LibraryDatabase;
    class UIRenderer;

    struct UIContext {
        AudioEngine* engine = nullptr;
        FFmpegDecoder* decoder = nullptr;
        LibraryDatabase* db = nullptr;
        ID3D11Device* device = nullptr;
        HWND hwnd = nullptr;
        UIRenderer* mainRenderer = nullptr;
    };
}
""")

    # 2. 创建各个组件的 .h 和 .cpp 模板
    for comp in COMPONENTS:
        h_path = os.path.join(UI_DIR, f"{comp}.h")
        cpp_path = os.path.join(UI_DIR, f"{comp}.cpp")

        if not os.path.exists(h_path):
            with open(h_path, "w", encoding="utf-8") as f:
                f.write(f"""#pragma once
#include "UIContext.h"

namespace Audio {{
    class {comp} {{
    public:
        void Render(const UIContext& ctx);
    }};
}}
""")

        if not os.path.exists(cpp_path):
            with open(cpp_path, "w", encoding="utf-8") as f:
                f.write(f"""#include "{comp}.h"
#include <imgui.h>

namespace Audio {{
    void {comp}::Render(const UIContext& ctx) {{
        // TODO: Implement {comp} rendering logic
    }}
}}
""")

def insert_into_itemgroup(lines, tag_name, items_str):
    """在对应的 <ItemGroup> 结束标签前插入新节点"""
    target_idx = -1
    in_target_group = False
    for i, line in enumerate(lines):
        if f"<{tag_name} " in line:
            in_target_group = True
        if in_target_group and "</ItemGroup>" in line:
            target_idx = i
            break

    if target_idx != -1:
        lines.insert(target_idx, items_str.rstrip('\n'))
    return lines

def update_vcxproj():
    if not os.path.exists(VCXPROJ_FILE):
        print(f"错误: 找不到 {VCXPROJ_FILE}")
        return

    with open(VCXPROJ_FILE, "r", encoding="utf-8") as f:
        content = f.read()

    lines = content.split('\n')

    # 准备要插入的 XML 字符串
    h_items = f"    <ClInclude Include=\"UI\\ui\\UIContext.h\" />\n"
    for comp in COMPONENTS:
        h_items += f"    <ClInclude Include=\"UI\\ui\\{comp}.h\" />\n"

    cpp_items = ""
    for comp in COMPONENTS:
        cpp_items += f"    <ClCompile Include=\"UI\\ui\\{comp}.cpp\" />\n"

    # 防重复检查
    if "UI\\ui\\UIContext.h" not in content:
        lines = insert_into_itemgroup(lines, "ClInclude", h_items)
        lines = insert_into_itemgroup(lines, "ClCompile", cpp_items)

        with open(VCXPROJ_FILE, "w", encoding="utf-8") as f:
            f.write('\n'.join(lines))
        print(f"成功更新 {VCXPROJ_FILE}")
    else:
        print(f"{VCXPROJ_FILE} 已经包含 UI 组件，跳过修改。")

def update_filters():
    if not os.path.exists(FILTERS_FILE):
        print(f"错误: 找不到 {FILTERS_FILE}")
        return

    with open(FILTERS_FILE, "r", encoding="utf-8") as f:
        content = f.read()

    lines = content.split('\n')

    if "UI Components" not in content:
        # 1. 添加 Filter 虚拟目录
        filter_guid = str(uuid.uuid4())
        filter_str = f"""    <Filter Include="UI Components">
      <UniqueIdentifier>{{{filter_guid}}}</UniqueIdentifier>
    </Filter>"""
        lines = insert_into_itemgroup(lines, "Filter", filter_str)

        # 2. 添加 ClInclude 映射
        h_items = f"""    <ClInclude Include="UI\\ui\\UIContext.h">
      <Filter>UI Components</Filter>
    </ClInclude>\n"""
        for comp in COMPONENTS:
            h_items += f"""    <ClInclude Include="UI\\ui\\{comp}.h">
      <Filter>UI Components</Filter>
    </ClInclude>\n"""
        lines = insert_into_itemgroup(lines, "ClInclude", h_items)

        # 3. 添加 ClCompile 映射
        cpp_items = ""
        for comp in COMPONENTS:
            cpp_items += f"""    <ClCompile Include="UI\\ui\\{comp}.cpp">
      <Filter>UI Components</Filter>
    </ClCompile>\n"""
        lines = insert_into_itemgroup(lines, "ClCompile", cpp_items)

        with open(FILTERS_FILE, "w", encoding="utf-8") as f:
            f.write('\n'.join(lines))
        print(f"成功更新 {FILTERS_FILE}")
    else:
        print(f"{FILTERS_FILE} 已经包含 UI Components 筛选器，跳过修改。")

if __name__ == "__main__":
    print("开始初始化 UI 组件...")
    create_files()
    print("已在 UI/ui/ 目录下生成所有模板文件。")
    update_vcxproj()
    update_filters()
    print("全部完成！请在 Visual Studio 中重新加载项目。")