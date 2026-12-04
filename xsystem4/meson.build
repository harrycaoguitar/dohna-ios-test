project('system4', 'c',
        meson_version: '>= 0.59',
        default_options : ['c_std=c11'])
if host_machine.subsystem() == 'ios'
    add_languages('objc', native : false)
    add_project_arguments('-DALLOW_HLL_STUBS', language : 'c')
endif
add_project_arguments('-D_DEFAULT_SOURCE', language : 'c')
add_project_arguments('-DXSYS4_DATA_DIR="' + get_option('prefix') / get_option('datadir') / 'xsystem4"', language : 'c')

if get_option('buildtype').startswith('release')
    add_project_arguments('-DRELEASE', language : 'c')
endif

static_libs = false
if host_machine.system() == 'windows'
    static_libs = true
endif

if host_machine.subsystem() == 'ios'
    zlib = meson.get_compiler('c').find_library('z')
else
    zlib = dependency('zlib', static : static_libs)
endif
libm = meson.get_compiler('c').find_library('m', required: false)
sdl2 = dependency('sdl2', static : static_libs)
ft2 = dependency('freetype2', static : static_libs)
ffi = dependency('libffi', static : static_libs)
pcre2 = dependency('libpcre2-8', static : static_libs)
if static_libs
    add_project_arguments('-DPCRE2_STATIC', language : 'c')
endif
tj = dependency('libturbojpeg', static : static_libs)
webp = dependency('libwebp', static : static_libs)
png = dependency('libpng', static : static_libs)
cglm = dependency('cglm', version : '>=0.9.2', fallback : ['cglm', 'cglm_dep'])
sndfile = dependency('sndfile', static : static_libs)

avcodec = dependency('libavcodec', version : '>=59.37.100', required: false, static : static_libs)
avformat = dependency('libavformat', required: false, static : static_libs)
avutil = dependency('libavutil', version : '>=57.28.100', required: false, static : static_libs)
swscale = dependency('libswscale', required: false, static : static_libs)

if host_machine.subsystem() == 'ios'
    gl_deps = []
    add_project_arguments('-DUSE_GLES', language : 'c')
else
    gles = dependency('glesv2', version : '>=3', required: get_option('opengles'))
    if gles.found()
        gl_deps = [gles]
        add_project_arguments('-DUSE_GLES', language : 'c')
    else
        gl = dependency('GL')
        glew = dependency('glew')
        gl_deps = [gl, glew]
    endif
endif

chibi = dependency('chibi-scheme', required : false, static : static_libs)
readline = dependency('readline', required : false, static : static_libs)

flex = find_program('flex')
bison = find_program('bison')

incdir = include_directories('include')

libsys4_proj = subproject('libsys4')
libsys4_dep = libsys4_proj.get_variable('libsys4_dep')

subdir('src')

if not meson.is_cross_build()
    viewport_test = executable('test-viewport', 'test/viewport.c',
            include_directories : incdir, dependencies : sdl2,
            c_args : ['-UNDEBUG'])
    test('viewport', viewport_test)
    test('parts-hit-transform', executable('test-parts-hit-transform',
            'test/parts-hit-transform.c', dependencies : cglm, c_args : ['-UNDEBUG']))
    test('string-numbers', executable('test-string-numbers', 'test/string-numbers.c',
            dependencies : libsys4_dep, c_args : ['-UNDEBUG']))
    test('resume-metadata', executable('test-resume-metadata', 'test/resume-metadata.c',
            dependencies : libsys4_dep, c_args : ['-UNDEBUG']))
endif

install_subdir('shaders', install_dir : get_option('datadir') / 'xsystem4')
install_subdir('fonts', install_dir : get_option('datadir') / 'xsystem4')
install_data('debugger.scm', install_dir : get_option('datadir') / 'xsystem4')
