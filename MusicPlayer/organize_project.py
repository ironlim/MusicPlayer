import os
import shutil

# 定义目标文件夹及其包含的文件
file_mapping = {
    "Core": [
        "AppConstants.h", "ConfigManager.cpp", "ConfigManager.h",
        "LocalizationManager.cpp", "LocalizationManager.h",
        "MusicPlayer.cpp", "MusicPlayer.h"
    ],
    "Audio": [
        "AudioEngine.cpp", "AudioEngine.h", "AudioRingBuffer.h", "AudioTypes.h",
        "FFmpegDecoder.cpp", "FFmpegDecoder.h",
        "WaveformGenerator.cpp", "WaveformGenerator.h"
    ],
    "Database": [
        "LibraryDatabase.cpp", "LibraryDatabase.h"
    ],
    "Network": [
        "CloudDownloader.cpp", "CloudDownloader.h"
    ],
    "UI": [
        "DesktopLyrics.h", "UIRenderer.cpp", "UIRenderer.h"
    ],
    "Utils": [
        "AlbumArtLoader.cpp", "AlbumArtLoader.h", "CommonUtils.h",
        "LyricsParser.cpp", "LyricsParser.h",
        "MetadataReader.cpp", "MetadataReader.h"
    ]
}

def organize_project():
    base_dir = os.getcwd()

    for folder, files in file_mapping.items():
        folder_path = os.path.join(base_dir, folder)
        # 如果文件夹不存在，则创建
        if not os.path.exists(folder_path):
            os.makedirs(folder_path)
            print(f"📁 Created directory: {folder}")

        # 移动文件
        for file in files:
            src_path = os.path.join(base_dir, file)
            dest_path = os.path.join(folder_path, file)

            if os.path.exists(src_path):
                shutil.move(src_path, dest_path)
                print(f"  └─ Moved {file} -> {folder}/")
            else:
                print(f"  [!] Warning: {file} not found in root directory.")

if __name__ == "__main__":
    print("Starting project organization...")
    organize_project()
    print("✅ Project organization complete.")