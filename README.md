# YUView <img align="right" src="https://raw.githubusercontent.com/IENT/YUView/develop/YUViewLib/images/IENT-YUView-256.png">

## 致谢与本分支说明 / Acknowledgement and Branch Notes

### 中文

感谢 YUView 原工程提供了清晰、稳定且高度可扩展的设计。现有的播放、分析、格式描述、像素处理和显示框架为本分支的功能扩展提供了非常好的基础。

本分支的修改主要面向 ISP、图像质量调试、显示链路验证以及相关方向的开发者，希望在查看和分析原始图像数据时提供更方便的工作流。基于 YUView 原有设计，本分支新增或增强了以下能力：

* 增强 raw YUV 与 raw RGB 文件的格式切换、格式记忆和帧范围刷新体验。
* 增加当前 raw YUV 或 raw RGB 帧导出能力，便于调试中间结果。
* 改进 raw 文件路径和文件名格式猜测，包括 UNC 路径和常见 RGB 文件名格式。
* 扩展 RGB 像素格式处理能力，包括 RGB565 等格式支持。
* 改进 RGB/YUV 相关的差异计算、显示和格式描述逻辑，便于 ISP 与显示效果分析。
* 支持浮点以及 u32 类型数据，方便查看 HDR、线性域、统计图以及 ISP 中间 buffer 等非常规像素数据。
* 新增不同分辨率图像间的对比能力，便于在缩放、裁剪、重采样或显示链路处理前后检查图像差异。

### English

We sincerely appreciate the original YUView project for its clean, stable, and highly extensible design. Its playback, analysis, format description, pixel processing, and display architecture provide an excellent foundation for the extensions in this branch.

The changes in this branch are mainly intended for developers working on ISP pipelines, image quality debugging, display path validation, and related areas. They aim to make raw image inspection and analysis more convenient. Based on YUView's original design, this branch adds or improves the following capabilities:

* Improved raw YUV and raw RGB format switching, per-format setting restoration, and frame range refresh behavior.
* Added export support for the current raw YUV or raw RGB frame to simplify intermediate-result debugging.
* Improved raw file path handling and filename-based format guessing, including UNC paths and common RGB filename patterns.
* Extended RGB pixel format handling, including RGB565 support.
* Improved RGB/YUV difference calculation, display, and format description logic for ISP and display analysis workflows.
* Added support for floating-point and u32 data to make it easier to inspect HDR, linear-domain, statistical, and ISP intermediate-buffer data.
* Added comparison support for images with different resolutions, helping developers inspect differences before and after scaling, cropping, resampling, or display-path processing.

### 生成说明 / Generation Note

当前分支中的修改与说明由 Codex（GPT-5）辅助生成。

The changes and notes in this branch were generated with assistance from Codex (GPT-5).

YUView is a QT based, cross-platform YUV player with an advanced analytic toolset.

## Build Status

![CI build](https://github.com/IENT/YUView/workflows/CI%20build/badge.svg?branch=develop)

## Description

At its core, YUView is a YUV player and analysis tool. However, it can do so much more:
* simple navigation/zooming in the video
* support for a wide variety of YUV formats using various subsamplings and bit depts
* support for raw RGB files, image files and image sequences
* direct decoding of raw h.265/HEVC bitstreams with visualization of internals like prediction modes and motion vectors and many more
* interface with visualization for the reference software decoders HM and JEM
* support for opening almost any file using FFmpeg
* image comparison using side-by-side and comparison view
* calculation and display of differences (in YUV or RGB colorspace)
* save and load playlists
* overlay the video with statistics data
* ... and many more

Further details of the features can be found either [here](http://ient.github.io/YUView) or 
in the [wiki](https://github.com/IENT/YUView/wiki).

Screenshot of YUView:

![YUView Main Window](https://raw.githubusercontent.com/IENT/YUView/gh-pages/images/Overview.png)

## Download

You can download precompiled binaries for Windows and MAC from the [release site](https://github.com/IENT/YUView/releases) which are all compiled on Github Actions. On the release page you can find:

 - Windows installer
 - Windows zip
 - Mac OS Application
 - Linux Appimage

On MacOS, just extract the zip file to your Application folder and remove it from quarantine:

> xattr -d com.apple.quarantine /Applications/YUView.app

If you have Ubuntu 22.04 or newer, you can get YUView from the official repo: `sudo apt install yuview`. For other Linux based platforms we are also on [flathub](https://flathub.org/apps/details/de.rwth_aachen.ient.YUView). More information on YUView on Linux can be found in out wiki page ["YUView on Linux"](https://github.com/IENT/YUView/wiki/YUView-on-Linux). 

If none of these apply to you, you can easily [build YUView yourself](https://github.com/IENT/YUView/wiki/Compile-YUView).

## Building

Compiling YUView from source is easy! We use qmake for the project so on all supported platforms you just have to install qt and run `qmake` and `make` to build YUView. There are no further dependent libraries. Alternatively, you can use the QTCreator if you prefer a GUI. More help on building YUView can be found in the [wiki](https://github.com/IENT/YUView/wiki/Compile-YUView).
