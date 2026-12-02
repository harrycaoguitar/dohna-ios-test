#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include <SDL.h>
#include <stdio.h>
#include <unistd.h>

/*
 * xsystem4 原入口点（编译时需将 xsystem4/src/system4.c 中的 main 重命名为 xsystem4_main）
 */
extern int xsystem4_main(int argc, char *argv[]);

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

        // 将存档根目录指向 Documents/，方便在 iPad「文件」App 中直接管理 多娜多娜/SaveData
        NSArray<NSString *> *docPaths = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES);
        if (docPaths.firstObject) {
            setenv("XSYSTEM4_HOME", docPaths.firstObject.UTF8String, 1);
            NSString *saveDir = [[docPaths.firstObject stringByAppendingPathComponent:@"多娜多娜"] stringByAppendingPathComponent:@"SaveData"];
            [[NSFileManager defaultManager] createDirectoryAtPath:saveDir withIntermediateDirectories:YES attributes:nil error:nil];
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

        // 切换工作目录到游戏目录，确保相对路径资源（Data/Shader.slk, Movie/Op.apeg）可被正确定位
        chdir(gameDir.UTF8String);
        printf("[iOS Launcher] Launching xsystem4 in: %s\n", gameDir.UTF8String);

        // 传入 GBK 编码与游戏目录参数启动 xsystem4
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
