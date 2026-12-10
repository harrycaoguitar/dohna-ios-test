#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include <math.h>
#include "gfx/viewport.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

/*
 * xsystem4 原入口点（编译时需将 xsystem4/src/system4.c 中的 main 重命名为 xsystem4_main）
 */
extern int xsystem4_main(int argc, char *argv[]);

bool gfx_ios_is_ipad(void) {
    return UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad;
}

SDL_Rect gfx_ios_safe_area(SDL_Window *window, int drawable_w, int drawable_h) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_UIKIT) {
        return (SDL_Rect){0};
    }
    UIView *view = info.info.uikit.window.rootViewController.view;
    CGSize size = view.bounds.size;
    if (size.width <= 0 || size.height <= 0 || drawable_w <= 0 || drawable_h <= 0) {
        return (SDL_Rect){0};
    }
    // Read every time: UIKit updates these when rotating or restoring the app.
    UIEdgeInsets insets = view.safeAreaInsets;
    int left = (int)ceil(insets.left * drawable_w / size.width);
    int right = (int)ceil(insets.right * drawable_w / size.width);
    int top = (int)ceil(insets.top * drawable_h / size.height);
    int bottom = (int)ceil(insets.bottom * drawable_h / size.height);
    return (SDL_Rect){left, top, MAX(0, drawable_w - left - right),
        MAX(0, drawable_h - top - bottom)};
}

static NSString *resolveGameDirectory(void) {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSArray<NSString *> *paths = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES);
    NSString *docsDir = paths.firstObject;
    NSString *gameDir = [docsDir stringByAppendingPathComponent:@"GameData"];

    // 首次启动自动创建 Documents/GameData 目录，方便在「文件」App 中可见
    if (![fm fileExistsAtPath:gameDir]) {
        [fm createDirectoryAtPath:gameDir withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *readme = [gameDir stringByAppendingPathComponent:@"README_放入游戏文件.txt"];
        NSString *tip = @"请将 pack_gamedata.py 生成的 GameData_iPad 内所有文件（AliceStart.ini、dohnadohna.ain、*.afa、Data/、Movie/）复制到此目录，然后重启 App。\n";
        [tip writeToFile:readme atomically:YES encoding:NSUTF8StringEncoding error:nil];
    }

    NSString *iniInDocs = [gameDir stringByAppendingPathComponent:@"AliceStart.ini"];
    if ([fm fileExistsAtPath:iniInDocs]) {
        return gameDir;
    }

    // 备用：检查 App Bundle 内是否直接打包了 GameData
    NSString *bundleGameDir = [[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:@"GameData"];
    NSString *iniInBundle = [bundleGameDir stringByAppendingPathComponent:@"AliceStart.ini"];
    if ([fm fileExistsAtPath:iniInBundle]) {
        return bundleGameDir;
    }

    return nil;
}

static void redirectLogsToDocuments(void) {
    NSArray<NSString *> *paths = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES);
    NSString *logPath = [paths.firstObject stringByAppendingPathComponent:@"xsystem4_debug.log"];
    freopen(logPath.UTF8String, "w", stdout);
    freopen(logPath.UTF8String, "a", stderr);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    printf("[iOS Launcher] Log initialized at: %s\n", logPath.UTF8String);
}

int SDL_main(int argc, char *argv[]) {
    @autoreleasepool {
        redirectLogsToDocuments();
        printf("[iOS Launcher] Presentation: %s\n", gfx_ios_is_ipad()
            ? "iPad Retina composition, native-aspect fit (no distortion or cropping)" : "phone safe-area aspect fit");

        // 将存档根目录指向 Documents/，方便在 iPad「文件」App 中直接管理 多娜多娜/SaveData
        NSArray<NSString *> *docPaths = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES);
        if (docPaths.firstObject) {
            setenv("XSYSTEM4_HOME", docPaths.firstObject.UTF8String, 1);
            NSString *saveDir = [[docPaths.firstObject stringByAppendingPathComponent:@"多娜多娜"] stringByAppendingPathComponent:@"SaveData"];
            [[NSFileManager defaultManager] createDirectoryAtPath:saveDir withIntermediateDirectories:YES attributes:nil error:nil];
        }

        // 记录 App Bundle 资源目录，供 text.c / video.c 在 chdir(gameDir) 后仍能找到 fonts/ 与 shaders/
        NSString *resDir = [[NSBundle mainBundle] resourcePath];
        if (resDir) {
            setenv("XSYS4_BUNDLE_DIR", resDir.UTF8String, 1);
            printf("[iOS Launcher] Bundle resourcePath: %s\n", resDir.UTF8String);
        }

        // iPad 触控与横屏优化参数
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");
        SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
        SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "1");
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

        NSString *gameDir = resolveGameDirectory();
        if (!gameDir) {
            printf("[iOS Launcher] ERROR: AliceStart.ini not found in Documents/GameData\n");
            SDL_ShowSimpleMessageBox(
                SDL_MESSAGEBOX_INFORMATION,
                "未检测到游戏数据",
                "请打开 iPad「文件」App -> 我的 iPad -> XSystem4 iPad -> GameData，放入 AliceStart.ini 与游戏资源后重启。",
                NULL
            );
            return 0;
        }

        // Merge only CG unlock keys. Story slots and Collection.asd stay independent.
        NSString *cgUnlock = [resDir stringByAppendingPathComponent:@"default-saves/AFCGMode.asd"];
        if (![[NSFileManager defaultManager] fileExistsAtPath:cgUnlock]) {
            cgUnlock = [gameDir stringByAppendingPathComponent:@"UnlockData/AFCGMode.asd"];
        }
        if ([[NSFileManager defaultManager] fileExistsAtPath:[gameDir stringByAppendingPathComponent:@"dohnadohna.ain"]]
                && [[NSFileManager defaultManager] fileExistsAtPath:cgUnlock]) {
            setenv("XSYSTEM4_CG_UNLOCK_FILE", cgUnlock.UTF8String, 1);
        }
        NSString *replayUnlock = [resDir stringByAppendingPathComponent:@"default-saves/Collection.asd"];
        if ([[NSFileManager defaultManager] fileExistsAtPath:[gameDir stringByAppendingPathComponent:@"dohnadohna.ain"]]
                && [[NSFileManager defaultManager] fileExistsAtPath:replayUnlock]) {
            setenv("XSYSTEM4_REPLAY_UNLOCK_FILE", replayUnlock.UTF8String, 1);
        }

        // 切换工作目录到游戏目录，确保相对路径资源（Data/Shader.slk, Movie/Op.apeg）可被正确定位
        chdir(gameDir.UTF8String);
        printf("[iOS Launcher] Launching xsystem4 in: %s\n", gameDir.UTF8String);

        // 解析 iPad 上保证可读的中文字体路径（优先系统苹方，回退到 App Bundle 内置全字库 HanaMinA.ttf）
        NSString *chosenFont = nil;
        NSArray<NSString *> *fontCandidates = @[
            @"/System/Library/Fonts/CoreUI/PingFang.ttc",
            @"/System/Library/Fonts/LanguageSupport/PingFang.ttc",
            @"/System/Library/Fonts/Core/PingFang.ttc",
            resDir ? [resDir stringByAppendingPathComponent:@"fonts/HanaMinA.ttf"] : @"",
            resDir ? [resDir stringByAppendingPathComponent:@"fonts/VL-Gothic-Regular.ttf"] : @""
        ];
        for (NSString *cand in fontCandidates) {
            if (cand.length == 0) continue;
            FILE *fp = fopen(cand.UTF8String, "rb");
            if (fp) {
                fclose(fp);
                chosenFont = cand;
                printf("[iOS Launcher] Selected font: %s\n", chosenFont.UTF8String);
                break;
            }
        }

        // 传入 GBK 编码、字体路径与游戏目录参数启动 xsystem4
        if (chosenFont) {
            char *x4_argv[] = {
                "xsystem4-ipad",
                "--encoding",
                "gbk",
                "--font-gothic",
                (char *)chosenFont.UTF8String,
                "--font-mincho",
                (char *)chosenFont.UTF8String,
                (char *)gameDir.UTF8String,
                NULL
            };
            return xsystem4_main(8, x4_argv);
        }
        char *x4_argv[] = {
            "xsystem4-ipad",
            "--encoding",
            "gbk",
            (char *)gameDir.UTF8String,
            NULL
        };
        return xsystem4_main(4, x4_argv);
    }
}
