version_h = vcs_tag(command : ['git', 'describe', 'HEAD'],
                    fallback : 'unknown version',
                    input : 'version.h.in',
                    output : 'version.h')

# sources for xsystem4
xsystem4 = [version_h,
            'audio.c',
            'audio_meta.c',
            'audio_mixer.c',
            'asset_manager.c',
            'base64.c',
            'cJSON.c',
            'draw.c',
            'effect.c',
            'ffi.c',
            'font_freetype.c',
            'font_fnl.c',
            'format.c',
            'hacks.c',
            'heap.c',
            'icon.c',
            'id_pool.c',
            'input.c',
            'json.c',
            'msgqueue.c',
            'page.c',
            'resume.c',
            'savedata.c',
            'scene.c',
            'screenshot.c',
            'sprite.c',
            'swf.c',
            'system4.c',
            'text.c',
            'util.c',
            'video.c',
            'vm.c',

            '3d/collision.c',
            '3d/debug.c',
            '3d/model.c',
            '3d/mpr.c',
            '3d/parser.c',
            '3d/particle.c',
            '3d/reign.c',
            '3d/renderer.c',
            '3d/s3de.c',
            '3d/save.c',

            'dungeon/dgn.c',
            'dungeon/dtx.c',
            'dungeon/dungeon.c',
            'dungeon/generator.c',
            'dungeon/map.c',
            'dungeon/mtrand43.c',
            'dungeon/polyobj.c',
            'dungeon/renderer.c',
            'dungeon/skybox.c',
            'dungeon/tes.c',

            'parts/activity.c',
            'parts/button.c',
            'parts/checkbox.c',
            'parts/construction.c',
            'parts/debug.c',
            'parts/flash.c',
            'parts/flat.c',
            'parts/input.c',
            'parts/layoutbox.c',
            'parts/message.c',
            'parts/motion.c',
            'parts/parts.c',
            'parts/radiobox.c',
            'parts/render.c',
            'parts/scrollbar.c',
            'parts/text.c',
            'parts/save.c',
            'parts/widget.c',

            'hll/ACXLoader.c',
            'hll/ADVSYS.c',
            'hll/AFAFactory.c',
            'hll/AliceLogo.c',
            'hll/AliceLogo2.c',
            'hll/AliceLogo3.c',
            'hll/AliceLogo4.c',
            'hll/AliceLogo5.c',
            'hll/AnteaterADVEngine.c',
            'hll/Array.c',
            'hll/BanMisc.c',
            'hll/Bitarray.c',
            'hll/CalcTable.c',
            'hll/CGManager.c',
            'hll/CharSpriteManager.c',
            'hll/ChipmunkSpriteEngine.c',
            'hll/ChrLoader.c',
            'hll/CommonSystemData.c',
            'hll/Confirm.c',
            'hll/Confirm2.c',
            'hll/Confirm3.c',
            'hll/CrayfishLogViewer.c',
            'hll/Cursor.c',
            'hll/DALKDemo.c',
            'hll/DALKEDemo.c',
            'hll/Data.c',
            'hll/DataFile.c',
            'hll/Discord.c',
            'hll/DrawDungeon.c',
            'hll/DrawEffect.c',
            'hll/DrawGraph.c',
            'hll/DrawMovie.c',
            'hll/DrawNumeral.c',
            'hll/DrawPluginManager.c',
            'hll/DrawRain.c',
            'hll/DrawRipple.c',
            'hll/DrawSimpleText.c',
            'hll/DrawSnow.c',
            'hll/File.c',
            'hll/File2.c',
            'hll/FileOperation.c',
            'hll/FillAngle.c',
            'hll/GoatGUIEngine.c',
            'hll/Gpx2Plus.c',
            'hll/GUIEngine.c',
            'hll/HTTPDownloader.c',
            'hll/iarray.c',
            'hll/IbisInputEngine.c',
            'hll/InputDevice.c',
            'hll/InputString.c',
            'hll/KiwiSoundEngine.c',
            'hll/LoadCG.c',
            'hll/MADLoader.c',
            'hll/MainEXFile.c',
            'hll/MainSurface.c',
            'hll/MamanyoDemo.c',
            'hll/MamanyoSDemo.c',
            'hll/MarmotModelEngine.c',
            'hll/Math.c',
            'hll/MapLoader.c',
            'hll/MenuMsg.c',
            'hll/MonsterInfo.c',
            'hll/MsgLogManager.c',
            'hll/MsgLogViewer.c',
            'hll/MsgSkip.c',
            'hll/MusicSystem.c',
            'hll/NewFont.c',
            'hll/OutputLog.c',
            'hll/P3MapSprite.c',
            'hll/P3SquareSprite.c',
            'hll/PassRegister.c',
            'hll/PastelChime2.c',
            'hll/PartsEngine.c',
            'hll/PixelRestore.c',
            'hll/PlayDemo.c',
            'hll/PlayMovie.c',
            'hll/ReignEngine.c',
            'hll/SACT2.c',
            'hll/SengokuRanceFont.c',
            'hll/SoundFilePlayer.c',
            'hll/Sound2ex.c',
            'hll/StoatSpriteEngine.c',
            'hll/StretchHelper.c',
            'hll/SystemService.c',
            'hll/SystemServiceEx.c',
            'hll/Timer.c',
            'hll/Toushin3Loader.c',
            'hll/vmAnime.c',
            'hll/vmArray.c',
            'hll/vmCG.c',
            'hll/vmChrLoader.c',
            'hll/vmCursor.c',
            'hll/vmDalkGaiden.c',
            'hll/vmData.c',
            'hll/vmDialog.c',
            'hll/vmDrawGauge.c',
            'hll/vmDrawMsg.c',
            'hll/vmDrawNumber.c',
            'hll/vmFile.c',
            'hll/vmGraph.c',
            'hll/vmGraphQuake.c',
            'hll/vmKey.c',
            'hll/vmMapLoader.c',
            'hll/vmMsgLog.c',
            'hll/vmMusic.c',
            'hll/vmSound.c',
            'hll/vmSprite.c',
            'hll/vmString.c',
            'hll/vmSurface.c',
            'hll/vmSystem.c',
            'hll/vmTimer.c',
            'hll/ValueEncryption.c',
            'hll/VSFile.c',
]

xsystem4_deps = [libm, zlib, sdl2, ft2, ffi, pcre2, cglm, sndfile, libsys4_dep] + gl_deps

if avcodec.found() and avformat.found() and avutil.found() and swscale.found()
    xsystem4 += 'movie_ffmpeg.c'
    xsystem4_deps += [avcodec, avformat, avutil, swscale]
else
    xsystem4 += 'movie_plmpeg.c'
endif

if get_option('debugger').allowed()
    add_project_arguments('-DDEBUGGER_ENABLED', language : 'c')
    xsystem4 += 'debug.c'
    xsystem4 += 'debug_info.c'
    xsystem4 += 'debugger_cmd.c'
    xsystem4 += 'debugger_dap.c'
    if chibi.found()
        xsystem4_deps += chibi
        xsystem4 += 'debugger_scm.c'
        add_project_arguments('-DHAVE_SCHEME', language : 'c')
    endif
    if readline.found()
        xsystem4_deps += readline
        add_project_arguments('-DHAVE_READLINE', language : 'c')
    endif
endif

static_link_args = []
if host_machine.system() == 'windows'
    static_link_args = ['-static', '-lstdc++']
elif host_machine.subsystem() == 'ios'
    xsystem4 += '../../ios-port/src/ios_launcher.m'
    ios_frameworks = dependency('appleframeworks', modules : [
        'Foundation', 'UIKit', 'QuartzCore', 'CoreGraphics',
        'OpenGLES', 'Metal', 'AudioToolbox', 'AVFoundation',
        'CoreAudio', 'GameController', 'CoreMotion', 'CoreHaptics'
    ])
    xsystem4_deps += ios_frameworks
    static_link_args = ['-ObjC', '-lSDL2main', '-lsharpyuv']
endif

winsys = 'console'
if get_option('buildtype').startswith('release')
    winsys = 'windows'
endif

engine = executable('xsystem4', xsystem4,
           dependencies : xsystem4_deps,
           c_args : ['-Wno-unused-parameter'],
           link_args : static_link_args,
           include_directories : incdir,
           win_subsystem : winsys,
           install : true)

if not meson.is_cross_build()
    passregister_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false
        elif source != 'hll/PassRegister.c' and source != 'system4.c'
            passregister_objects += engine.extract_objects(source)
        endif
    endforeach
    test('passregister-import', executable('test-passregister-import',
            ['../test/passregister-import.c', '../test/engine-runtime.c', version_h],
            objects : passregister_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'))
    archive_prefix_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false
        elif source != 'asset_manager.c' and source != 'hll/AFAFactory.c' and source != 'system4.c'
            archive_prefix_objects += engine.extract_objects(source)
        endif
    endforeach
    test('archive-prefix', executable('test-archive-prefix',
            ['../test/archive-prefix.c', '../test/engine-runtime.c', version_h],
            objects : archive_prefix_objects, dependencies : xsystem4_deps, include_directories : incdir,
            c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'),
            args : ['../GameData_iPad'], workdir : meson.project_source_root(), is_parallel : false)
    ownership_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false # generated version header, not an object
        elif source != 'vm.c' and source != 'system4.c'
            ownership_objects += engine.extract_objects(source)
        endif
    endforeach
    test('vm-reference-ownership', executable('test-vm-reference-ownership',
            ['../test/vm-reference-ownership.c', '../test/engine-runtime.c', version_h],
            objects : ownership_objects,
            dependencies : xsystem4_deps, include_directories : incdir,
            c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'))
    test('system-confirm', executable('test-system-confirm',
            ['../test/system-confirm.c', '../test/engine-runtime.c', version_h],
            objects : ownership_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'))
    hashmap_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false
        elif source != 'ffi.c' and source != 'system4.c'
            hashmap_objects += engine.extract_objects(source)
        endif
    endforeach
    test('hashmap-snapshot', executable('test-hashmap-snapshot',
            ['../test/hashmap-snapshot.c', '../test/engine-runtime.c', version_h],
            objects : hashmap_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'))
    test('string-split', executable('test-string-split',
            ['../test/string-split.c', '../test/engine-runtime.c', version_h],
            objects : hashmap_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'))
    mainex_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false
        elif source != 'hll/MainEXFile.c' and source != 'system4.c'
            mainex_objects += engine.extract_objects(source)
        endif
    endforeach
    test('mainex-snapshot', executable('test-mainex-snapshot',
            ['../test/mainex-snapshot.c', '../test/engine-runtime.c', version_h],
            objects : mainex_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'))
    advlog_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false
        elif source != 'hll/AnteaterADVEngine.c' and source != 'system4.c'
            advlog_objects += engine.extract_objects(source)
        endif
    endforeach
    test('advlog-snapshot', executable('test-advlog-snapshot',
            ['../test/advlog-snapshot.c', '../test/engine-runtime.c', version_h],
            objects : advlog_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'))
    system_snapshot_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false
        elif source != 'hll/SystemService.c' and source != 'system4.c'
            system_snapshot_objects += engine.extract_objects(source)
        endif
    endforeach
    test('system-service-snapshot', executable('test-system-service-snapshot',
            ['../test/system-service-snapshot.c', '../test/engine-runtime.c', version_h],
            objects : system_snapshot_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'), args : ['src'])
    graph_save_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false
        elif source != 'savedata.c' and source != 'system4.c'
            graph_save_objects += engine.extract_objects(source)
        endif
    endforeach
    test('json-save-atomic', executable('test-json-save-atomic',
            ['../test/json-save-atomic.c', '../test/engine-runtime.c', version_h],
            objects : graph_save_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG'],
            link_args : static_link_args, win_subsystem : 'console'), args : ['src'])
    test('replay-unlock-import', executable('test-replay-unlock-import',
            ['../test/replay-unlock-import.c', '../test/engine-runtime.c', version_h],
            objects : graph_save_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'),
            args : ['src', '../ios-port/default-saves/Collection.asd'])
    test('struct-save-graph', executable('test-struct-save-graph',
            ['../test/struct-save-graph.c', '../test/engine-runtime.c', version_h],
            objects : graph_save_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'), args : ['src', '../GameData_iPad/dohnadohna.ain'])
    kiwi_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false
        elif source != 'hll/KiwiSoundEngine.c' and source != 'system4.c'
            kiwi_objects += engine.extract_objects(source)
        endif
    endforeach
    kiwi_test = executable('test-kiwi-audio',
            ['../test/kiwi-audio.c', '../test/engine-runtime.c', version_h],
            objects : kiwi_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console')
    foreach mode : ['defaults', 'configured', 'legacy']
        test('kiwi-audio-' + mode, kiwi_test,
                args : ['../GameData_iPad', mode], is_parallel : false)
    endforeach
    mixer_preference_objects = []
    first_source = true
    foreach source : xsystem4
        if first_source
            first_source = false
        elif source != 'system4.c' and source != 'audio_mixer.c'
            mixer_preference_objects += engine.extract_objects(source)
        endif
    endforeach
    test('mixer-preferences', executable('test-mixer-preferences',
            ['../test/mixer-preferences.c', '../test/engine-runtime.c', version_h],
            objects : mixer_preference_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'), is_parallel : false)
    test('mixer-focus', executable('test-mixer-focus',
            ['../test/mixer-focus.c', '../test/engine-runtime.c', version_h],
            objects : mixer_preference_objects, dependencies : xsystem4_deps,
            include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
            link_args : static_link_args, win_subsystem : 'console'),
            workdir : meson.project_source_root(), is_parallel : false)
    if host_machine.system() == 'windows'
        timer_math_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c'
                timer_math_objects += engine.extract_objects(source)
            endif
        endforeach
        test('timer-math-overloads', executable('test-timer-math-overloads',
                ['../test/timer-math-overloads.c', '../test/engine-runtime.c', version_h],
                objects : timer_math_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                args : ['../GameData_iPad/dohnadohna.ain'],
                workdir : meson.project_source_root(), is_parallel : false)
        foreach font_case : [['system', 'C:/Windows/Fonts/msyh.ttc'],
                             ['bundled', 'fonts/HanaMinA.ttf']]
            test('parts-font-style-' + font_case[0], executable('test-parts-font-style-' + font_case[0],
                    ['../test/parts-font-style.c', '../test/engine-runtime.c', version_h],
                    objects : timer_math_objects, dependencies : xsystem4_deps,
                    include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                    link_args : static_link_args, win_subsystem : 'console'),
                    args : [font_case[1]], workdir : meson.project_source_root(), is_parallel : false)
        endforeach
        test('backlog-unit-ownership', executable('test-backlog-unit-ownership',
                ['../test/backlog-unit-ownership.c', '../test/engine-runtime.c', version_h],
                objects : ownership_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                args : ['../GameData_iPad/dohnadohna.ain'],
                workdir : meson.project_source_root(), is_parallel : false)
        wheel_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'input.c' and source != 'parts/input.c' and source != 'parts/save.c' and source != 'hll/PartsEngine.c'
                wheel_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-wheel', executable('test-parts-wheel',
                ['../test/parts-wheel.c', '../test/engine-runtime.c', version_h],
                objects : wheel_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                args : ['../GameData_iPad/dohnadohna.ain'],
                workdir : meson.project_source_root(), is_parallel : false)
        test('parts-drag', executable('test-parts-drag',
                ['../test/parts-drag.c', '../test/engine-runtime.c', version_h],
                objects : wheel_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                args : ['../GameData_iPad/dohnadohna.ain'],
                workdir : meson.project_source_root(), is_parallel : false)
        test('parts-swipe', executable('test-parts-swipe',
                ['../test/parts-swipe.c', '../test/engine-runtime.c', version_h],
                objects : wheel_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                args : ['../GameData_iPad/dohnadohna.ain'],
                workdir : meson.project_source_root(), is_parallel : false)
        layout_measure_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/layoutbox.c'
                layout_measure_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-layout-measure', executable('test-parts-layout-measure',
                ['../test/parts-layout-measure.c', '../test/engine-runtime.c', version_h],
                objects : layout_measure_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        history_display_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/construction.c' and source != 'parts/save.c' and source != 'hll/PartsEngine.c'
                history_display_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-history-display', executable('test-parts-history-display',
                ['../test/parts-history-display.c', '../test/engine-runtime.c', version_h],
                objects : history_display_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        footer_default_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/activity.c' and source != 'parts/save.c'
                footer_default_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-footer-default', executable('test-parts-footer-default',
                ['../test/parts-footer-default.c', '../test/engine-runtime.c', version_h],
                objects : footer_default_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        test('parts-outline-layout', executable('test-parts-outline-layout',
                ['../test/parts-outline-layout.c', '../test/engine-runtime.c', version_h],
                objects : footer_default_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        alpha_text_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/construction.c' and source != 'parts/save.c' and source != 'parts/activity.c' and source != 'hll/PartsEngine.c'
                alpha_text_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-alpha-text', executable('test-parts-alpha-text',
                ['../test/parts-alpha-text.c', '../test/engine-runtime.c', version_h],
                objects : alpha_text_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        test('parts-config-surface', executable('test-parts-config-surface',
                ['../test/parts-config-surface.c', '../test/engine-runtime.c', version_h],
                objects : alpha_text_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        panel_size_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/parts.c'
                panel_size_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-panel-size', executable('test-parts-panel-size',
                ['../test/parts-panel-size.c', '../test/engine-runtime.c', version_h],
                objects : panel_size_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        route_shape_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/construction.c' and source != 'parts/save.c' and source != 'hll/PartsEngine.c'
                route_shape_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-route-shapes', executable('test-parts-route-shapes',
                ['../test/parts-route-shapes.c', '../test/engine-runtime.c', version_h],
                objects : route_shape_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        reverse_math_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/parts.c' and source != 'parts/save.c' and source != 'hll/PartsEngine.c' and source != 'hll/Math.c'
                reverse_math_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-reverse-math', executable('test-parts-reverse-math',
                ['../test/parts-reverse-math.c', '../test/engine-runtime.c', version_h],
                objects : reverse_math_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        text_scale_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'text.c'
                text_scale_objects += engine.extract_objects(source)
            endif
        endforeach
        test('text-scale', executable('test-text-scale',
                ['../test/text-scale.c', '../test/engine-runtime.c', version_h],
                objects : text_scale_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        cursor_policy_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'input.c' and source != 'hll/SystemService.c' and source != 'hll/IbisInputEngine.c'
                cursor_policy_objects += engine.extract_objects(source)
            endif
        endforeach
        test('cursor-policy', executable('test-cursor-policy',
                ['../test/cursor-policy.c', '../test/engine-runtime.c', version_h],
                objects : cursor_policy_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                args : ['../GameData_iPad/dohnadohna.ain'],
                workdir : meson.project_source_root(), is_parallel : false)
        touch_event_objects = []
        mobile_presentation_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'input.c'
                touch_event_objects += engine.extract_objects(source)
            endif
        endforeach
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'video.c'
                mobile_presentation_objects += engine.extract_objects(source)
            endif
        endforeach
        test('mobile-presentation', executable('test-mobile-presentation',
                ['../test/mobile-presentation.c', '../test/engine-runtime.c', version_h],
                objects : mobile_presentation_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        test('touch-events', executable('test-touch-events',
                ['../test/touch-events.c', '../test/engine-runtime.c', version_h],
                objects : touch_event_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        editor_guide_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/activity.c' and source != 'parts/save.c'
                editor_guide_objects += engine.extract_objects(source)
            endif
        endforeach
        preview_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/activity.c' and source != 'parts/save.c' and source != 'hll/PartsEngine.c'
                preview_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-message-preview', executable('test-parts-message-preview',
                ['../test/parts-message-preview.c', '../test/engine-runtime.c', version_h],
                objects : preview_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        test('parts-widget-style', executable('test-parts-widget-style',
                ['../test/parts-widget-style.c', '../test/engine-runtime.c', version_h],
                objects : editor_guide_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        foreach font_case : [['system', 'C:/Windows/Fonts/msyh.ttc'], ['bundled', 'fonts/HanaMinA.ttf']]
            test('parts-label-centering-' + font_case[0], executable('test-parts-label-centering-' + font_case[0],
                    ['../test/parts-label-centering.c', '../test/engine-runtime.c', version_h],
                    objects : editor_guide_objects, dependencies : xsystem4_deps,
                    include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                    link_args : static_link_args, win_subsystem : 'console'),
                    args : [font_case[1]], workdir : meson.project_source_root(), is_parallel : false)
        endforeach
        test('parts-editor-guides', executable('test-parts-editor-guides',
                ['../test/parts-editor-guides.c', '../test/engine-runtime.c', version_h],
                objects : editor_guide_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        font_bitmap_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'font_freetype.c'
                font_bitmap_objects += engine.extract_objects(source)
            endif
        endforeach
        test('font-bitmap-pitch', executable('test-font-bitmap-pitch',
                ['../test/font-bitmap-pitch.c', '../test/engine-runtime.c', version_h],
                objects : font_bitmap_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        movie_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c'
                movie_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-movie', executable('test-parts-movie',
                ['../test/parts-movie.c', '../test/engine-runtime.c', version_h],
                objects : movie_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                args : ['../GameData_iPad'], workdir : meson.project_source_root(), is_parallel : false)
        shapes_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/construction.c' and source != 'hll/PartsEngine.c' and source != 'parts/activity.c' and source != 'parts/save.c'
                shapes_objects += engine.extract_objects(source)
            endif
        endforeach
        test('parts-construction-shapes', executable('test-parts-construction-shapes',
                ['../test/parts-construction-shapes.c', '../test/engine-runtime.c', version_h],
                objects : shapes_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        backscene_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'parts/save.c'
                backscene_objects += engine.extract_objects(source)
            endif
        endforeach
        test('backscene-snapshot', executable('test-backscene-snapshot',
                ['../test/backscene-snapshot.c', '../test/engine-runtime.c', version_h],
                objects : backscene_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console'),
                workdir : meson.project_source_root(), is_parallel : false)
        render_objects = []
        first_source = true
        foreach source : xsystem4
            if first_source
                first_source = false
            elif source != 'system4.c' and source != 'hll/PartsEngine.c' and source != 'parts/save.c' and source != 'parts/parts.c' and source != 'parts/activity.c'
                render_objects += engine.extract_objects(source)
            endif
        endforeach
        gradient_test = executable('test-parts-alpha-gradient',
                ['../test/parts-alpha-gradient.c', '../test/engine-runtime.c', version_h],
                objects : render_objects, dependencies : xsystem4_deps,
                include_directories : incdir, c_args : ['-UNDEBUG', '-Wno-unused-parameter'],
                link_args : static_link_args, win_subsystem : 'console')
        test('parts-alpha-gradient', gradient_test,
                workdir : meson.project_source_root(), is_parallel : false)
    endif
endif
