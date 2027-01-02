project(
  'duke-builder',
  'cpp',
  version: '0.7.1',
  default_options: [
    # Sanitizers are opt-in; release artifacts must not require their runtimes.
    'b_sanitize=none',
    'b_lundef=false',
    'cpp_std=c++17',
    'warning_level=3',
  ],
)

# Configure Objective-C++ before resource generation or any build targets.
if host_machine.system() == 'darwin'
  add_languages('objcpp', native: false)
  add_project_arguments('-std=c++17', language: 'objcpp')
endif

# Framework discovery on macOS needs explicit modules for directly used headers.
# Treat Qt headers as external so their compiler extensions do not emit project warnings.
qt6 = dependency('qt6', modules: ['Core', 'Gui', 'Widgets', 'OpenGL', 'OpenGLWidgets'],
  include_type: 'system')
qt6_module = import('qt6')
tutorial_resources = qt6_module.compile_resources(sources: 'tutorials/tutorials.qrc')
icon_resources = []
if host_machine.system() != 'darwin'
  icon_resources = qt6_module.compile_resources(sources: 'icons/icons.qrc')
endif
cpp = meson.get_compiler('cpp')

libduke_root = meson.current_source_dir() / '..' / 'libduke'
libduke_version_header = vcs_tag(
  input: 'src/libduke_version.h.in',
  output: 'libduke_version.h',
  command: ['git', '-C', libduke_root, 'rev-parse', '--short', 'HEAD'],
  fallback: 'unknown',
)
fs = import('fs')
libduke_build = libduke_root / get_option('libduke_build_dir')
libduke_libraries = []
foreach name : ['duke', 'duke-render']
  archive = libduke_build / ('lib' + name + '.a')
  if host_machine.system() == 'windows' and fs.is_file(archive)
    # Meson can produce .a static archives alongside .lib DLL import libraries
    # on Windows. Pass the archive explicitly: MSVC's library-name lookup uses
    # .lib, and picking the import library would silently enable dynamic linking.
    libduke_libraries += declare_dependency(link_args: [archive])
    message('Linking static libduke archive: ' + archive)
  else
    libduke_libraries += cpp.find_library(name,
      dirs: libduke_build, static: true, required: true)
  endif
endforeach
libduke = libduke_libraries[0]
libduke_render = libduke_libraries[1]
libduke_inc = include_directories('../libduke/include', '../libduke/third_party/sokol')
renderer_dependencies = [libduke_render, libduke, dependency('threads')]
if host_machine.system() == 'linux'
  renderer_dependencies += [dependency('gl'), cpp.find_library('dl')]
elif host_machine.system() == 'windows'
  renderer_dependencies += cpp.find_library('opengl32')
elif host_machine.system() == 'darwin'
  renderer_dependencies += dependency('appleframeworks', modules: ['OpenGL', 'CoreGraphics', 'AppKit'])
endif

qt_dependencies = [qt6]
qt_is_static = cpp.compiles('''
  #include <QtCore/qglobal.h>
  #ifndef QT_STATIC
  #error Qt is not static
  #endif
  int main() { return 0; }
''', dependencies: qt6, name: 'Qt is statically built')
# Some Linux static Qt packages omit BLAKE2 from their dependency metadata.
# Probe the actual Qt configuration and link interface rather than requiring a
# system library on Windows, shared Qt, or correctly packaged static Qt builds.
if host_machine.system() == 'linux'
  if qt_is_static
    qt_hash_probe = '''
      #include <QtCore/QCryptographicHash>
      #include <QtCore/QByteArray>
      int main() {
        return QCryptographicHash::hash(QByteArray("probe"),
            QCryptographicHash::Blake2b_512).isEmpty();
      }
    '''
    if not cpp.links(qt_hash_probe, dependencies: qt_dependencies,
                     name: 'Qt hashing links with declared dependencies')
      libb2 = cpp.find_library('b2', required: false)
      if not libb2.found()
        error('Static Qt hashing cannot link. Check Qt dependency metadata; this Linux Qt package may require the libb2 development package.')
      endif
      if not cpp.links(qt_hash_probe, dependencies: qt_dependencies + [libb2],
                       name: 'Qt hashing links with libb2 workaround')
        error('Static Qt hashing still cannot link with libb2. Check Qt dependency metadata and meson-logs/meson-log.txt for the missing dependencies.')
      endif
      qt_dependencies += [libb2]
      message('Applying Linux static Qt libb2 dependency workaround')
    endif
  endif
endif
app_dependencies = qt_dependencies + [libduke, dependency('zlib')]
app_cpp_args = []
image_format_dependencies = qt_dependencies
image_format_cpp_args = []
if qt_is_static
  jpeg_plugin = dependency('qt6-qtQJpegPlugin', required: true)
  app_dependencies += [jpeg_plugin]
  app_cpp_args += '-DDUKE_BUILDER_STATIC_JPEG_PLUGIN'
  image_format_dependencies += [jpeg_plugin]
  image_format_cpp_args += '-DDUKE_BUILDER_STATIC_JPEG_PLUGIN'
endif

qt_test = dependency('qt6', modules: ['Test'], include_type: 'system')
mapdocument_moc = qt6_module.compile_moc(sources: 'tests/unit/mapdocument_test.cpp')
mapdocument_test = executable(
  'mapdocument-test',
  ['tests/unit/mapdocument_test.cpp', 'src/mapdocument.cpp', mapdocument_moc],
  include_directories: include_directories('src'),
  dependencies: qt_dependencies + [qt_test],
)
test('mapdocument', mapdocument_test, suite: ['unit'])

mapsave_moc = qt6_module.compile_moc(sources: 'tests/integration/mapsave_test.cpp')
mapsave_test = executable(
  'mapsave-test',
  ['tests/integration/mapsave_test.cpp', mapsave_moc, 'src/mapsave.cpp', 'src/mapload.cpp', 'src/mapdocument.cpp'],
  include_directories: [include_directories('src'), libduke_inc],
  dependencies: app_dependencies + [qt_test],
)
# Exercises complete round trips at the v8 limits (4096 sectors/16384 walls).
# Allow slower debug/sanitizer builds on hosted runners to finish these fixtures.
test('mapsave', mapsave_test, suite: ['integration', 'persistence'], timeout: 120)

roundtrip_moc = qt6_module.compile_moc(sources: 'tests/integration/map_roundtrip_test.cpp')
roundtrip_test = executable('map-roundtrip-test',
  ['tests/integration/map_roundtrip_test.cpp', roundtrip_moc, 'src/mapsave.cpp', 'src/mapload.cpp', 'src/mapdocument.cpp'],
  include_directories: [include_directories('src'), libduke_inc],
  dependencies: app_dependencies + [qt_test])
test('map-roundtrip', roundtrip_test, suite: ['integration', 'persistence'], timeout: 120)

tror_moc = qt6_module.compile_moc(sources: 'tests/integration/tror_test.cpp')
tror_test = executable('tror-test',
  ['tests/integration/tror_test.cpp', tror_moc, 'src/mapdocument.cpp', 'src/mapload.cpp', 'src/mapsave.cpp',
   'src/recovery.cpp', 'src/previewcamera.cpp'],
  include_directories: [include_directories('src'), libduke_inc],
  dependencies: app_dependencies + [qt_test])
test('tror', tror_test, suite: ['integration', 'persistence'])

# GUI and persistence are filters within the integration suite.
gui_test_includes = [include_directories('src', 'tests/fixtures'), libduke_inc]
grp_test_dependencies = app_dependencies
grp_test_args = []
# Keep tests independent of the host's desktop and third-party style plugins.
gui_test_environment = environment({
  'QT_QPA_PLATFORM': 'minimal',
  'QT_STYLE_OVERRIDE': 'Fusion',
})
if cpp.compiles('''
    #include <QtCore/qglobal.h>
    #ifndef QT_STATIC
    #error Qt is not static
    #endif
    int main() { return 0; }
  ''', dependencies: qt6, name: 'GRP tests use static Qt')
  qt_test_prefix = dependency('Qt6Core').get_variable(pkgconfig: 'prefix')
  grp_test_dependencies += cpp.find_library('qminimal',
    dirs: qt_test_prefix / 'plugins/platforms', static: true)
  grp_test_args += '-DDUKE_BUILDER_STATIC_MINIMAL_PLUGIN'
endif
grpfilemanager_moc = qt6_module.compile_moc(sources: 'tests/integration/grpfilemanager_test.cpp')
grpfilemanager_test = executable('grpfilemanager-test',
  ['tests/integration/grpfilemanager_test.cpp', grpfilemanager_moc, 'src/grpfilemanagerwindow.cpp'],
  include_directories: gui_test_includes,
  cpp_args: grp_test_args,
  dependencies: grp_test_dependencies + [qt_test])
test('grpfilemanager', grpfilemanager_test, suite: ['integration', 'gui'], env: gui_test_environment)

texturebrowser_moc = qt6_module.compile_moc(sources: 'tests/integration/texturebrowser_test.cpp')
texturebrowser_test = executable('texturebrowser-test',
  ['tests/integration/texturebrowser_test.cpp', texturebrowser_moc, 'src/texturebrowserwindow.cpp',
   'src/texturebrowserwidget.cpp', 'src/texturecatalog.cpp', 'src/mapdocument.cpp'],
  include_directories: gui_test_includes,
  cpp_args: grp_test_args,
  dependencies: grp_test_dependencies + [qt_test])
test('texturebrowser', texturebrowser_test, suite: ['integration', 'gui'], env: gui_test_environment)

propertiespanel_moc = qt6_module.compile_moc(sources: 'tests/integration/propertiespanel_test.cpp')
propertiespanel_test = executable('propertiespanel-test',
  ['tests/integration/propertiespanel_test.cpp', propertiespanel_moc, 'src/propertiespanel.cpp',
   'src/angledial.cpp', 'src/propertyvaluedelegate.cpp', 'src/texturepropertyeditor.cpp',
   'src/texturevalueedit.cpp', 'src/texturebrowserwindow.cpp', 'src/texturebrowserwidget.cpp',
   'src/texturecatalog.cpp', 'src/mapeditor.cpp', 'src/stairplan.cpp', 'src/effectchannels.cpp', 'src/mapdocument.cpp',
   'src/mapsave.cpp', 'src/mapload.cpp'],
  include_directories: gui_test_includes,
  cpp_args: grp_test_args,
  dependencies: grp_test_dependencies + [qt_test])
test('propertiespanel', propertiespanel_test, suite: ['integration', 'gui'], env: gui_test_environment)

mapeditor_drawing_moc = qt6_module.compile_moc(sources: 'tests/integration/mapeditor_drawing_test.cpp')
mapeditor_drawing_test = executable('mapeditor-drawing-test',
  ['tests/integration/mapeditor_drawing_test.cpp', 'src/mapeditor.cpp', 'src/stairplan.cpp', 'src/effectchannels.cpp', 'src/mapdocument.cpp',
   'src/mapsave.cpp', 'src/mapload.cpp', mapeditor_drawing_moc],
  include_directories: gui_test_includes,
  cpp_args: grp_test_args,
  dependencies: grp_test_dependencies + [qt_test])
test('mapeditor-drawing', mapeditor_drawing_test, suite: ['integration', 'gui'], env: gui_test_environment)

sequences_moc = qt6_module.compile_moc(sources: 'tests/integration/geometry_sequences_test.cpp')
sequences_test = executable('geometry-sequences-test',
  ['tests/integration/geometry_sequences_test.cpp', sequences_moc, 'src/mapeditor.cpp', 'src/stairplan.cpp', 'src/effectchannels.cpp',
   'src/mapdocument.cpp', 'src/mapload.cpp', 'src/mapsave.cpp'],
  include_directories: gui_test_includes,
  cpp_args: grp_test_args,
  dependencies: grp_test_dependencies + [qt_test])
test('geometry-sequences', sequences_test, suite: ['integration', 'gui'], env: gui_test_environment)

mapeditor_trorlayers_moc = qt6_module.compile_moc(sources: 'tests/integration/mapeditor_trorlayers_test.cpp')
mapeditor_trorlayers_test = executable('mapeditor-trorlayers-test',
  ['tests/integration/mapeditor_trorlayers_test.cpp', 'src/mapeditor.cpp', 'src/stairplan.cpp', 'src/effectchannels.cpp', 'src/mapdocument.cpp',
   'src/mapsave.cpp', 'src/mapload.cpp', mapeditor_trorlayers_moc],
  include_directories: gui_test_includes,
  cpp_args: grp_test_args,
  dependencies: grp_test_dependencies + [qt_test])
test('mapeditor-trorlayers', mapeditor_trorlayers_test, suite: ['integration', 'gui'], env: gui_test_environment)


texturecatalog_moc = qt6_module.compile_moc(sources: 'tests/unit/texturecatalog_test.cpp')
texturecatalog_test = executable(
  'texturecatalog-test',
  ['tests/unit/texturecatalog_test.cpp', texturecatalog_moc, 'src/texturecatalog.cpp', 'src/mapdocument.cpp'],
  include_directories: include_directories('src'),
  dependencies: qt_dependencies + [qt_test],
)
test('texturecatalog', texturecatalog_test, suite: ['unit'])

eduke32launch_moc = qt6_module.compile_moc(sources: 'tests/unit/eduke32launch_test.cpp')
eduke32launch_test = executable(
  'eduke32launch-test',
  'tests/unit/eduke32launch_test.cpp', eduke32launch_moc,
  include_directories: include_directories('src'),
  dependencies: qt_dependencies + [qt_test],
)
test('eduke32launch', eduke32launch_test, suite: ['unit'])

if host_machine.system() == 'darwin' and qt_is_static
  # Conan lists the Cocoa archive and its required Apple frameworks separately.
  app_dependencies += [dependency('qt6-qtQCocoaIntegrationPlugin'),
                       dependency('qt6-QCocoaIntegrationPlugin')]
  app_cpp_args += '-DDUKE_BUILDER_STATIC_COCOA_PLUGIN'
endif

if host_machine.system() == 'linux' and qt_is_static
  xcb_plugin = dependency('qt6-qtQXcbIntegrationPlugin')
  # Conan omits the static GLX integration plugin from its pkg-config metadata.
  qt_prefix = xcb_plugin.get_variable(pkgconfig: 'prefix')
  xcb_glx_plugin = cpp.find_library('qxcb-glx-integration',
    dirs: qt_prefix / 'plugins/xcbglintegrations', static: true, required: true)
  app_dependencies += [xcb_plugin, xcb_glx_plugin, dependency('xcb-glx')]
  app_cpp_args += '-DDUKE_BUILDER_STATIC_XCB_PLUGIN'
endif

prefab_resources = qt6_module.compile_resources(sources: 'prefabs/prefabs.qrc')
app_sources = [
    prefab_resources, 'src/prefablibrary.cpp', 'src/prefab.cpp', 'src/prefabzip.cpp',
    libduke_version_header,
    'src/walltexturealignment.cpp',
    'src/shortcuthelp.cpp',
    'src/recovery.cpp',
    'src/mapview3d.cpp',
    'src/playerstartmarker.cpp',
    'src/previewcamera.cpp',
    'src/angledial.cpp',
    'src/angledial.h',
    'src/propertyvaluedelegate.cpp',
    'src/propertyvaluedelegate.h',
    'src/texturepropertyeditor.cpp',
    'src/texturepropertyeditor.h',
    'src/texturevalueedit.cpp',
    'src/texturevalueedit.h',
    'src/toolbariconengine.cpp',
    'src/toolbariconengine.h',
    'src/mapinfowindow.cpp',
    'src/mapinfowindow.h',
    'src/propertiespanel.cpp',
    'src/propertiespanel.h',
    'src/mainwindow.cpp',
    'src/mapproblemswindow.cpp',
    'src/effectwindow.cpp', 'src/effectplan.cpp',
    'src/mainwindow.h',
    'src/mapdocument.cpp',
    'src/mapdocument.h',
    'src/mapsave.cpp',
    'src/mapsave.h',
    'src/mapload.cpp',
    'src/mapeditor.cpp', 'src/stairplan.cpp', 'src/effectchannels.cpp',
    'src/mapeditor.h', 'src/playerclearance.h', 'src/dukescale.h',
    'src/settingsdialog.cpp',
    'src/settingsdialog.h',
    'src/texturebrowserwidget.cpp',
    'src/texturebrowserwidget.h',
    'src/texturecatalog.cpp',
    'src/texturecatalog.h',
    'src/texturebrowserwindow.cpp',
    'src/texturebrowserwindow.h',
    'src/grpfilemanagerwindow.cpp',
    'src/grpfilemanagerwindow.h',
  ]

# Cocoa exposes relative motion independently of the pointer position.
if host_machine.system() == 'darwin'
  app_sources += ['src/mapview3d_macos.mm']
endif

# Qt supplies the Windows GUI entry point that forwards to main(). Keep this
# dependency on the application only; test executables retain their consoles.
gui_entrypoint = []
windows_resources = []
if host_machine.system() == 'windows'
  gui_entrypoint += dependency('qt6', modules: ['Core'], main: true, include_type: 'system')
  windows_resources = import('windows').compile_resources(
    'packaging/windows/dukebuilder.rc',
    include_directories: include_directories('icons'),
    depend_files: files('icons/dukebuilder.ico'),
  )
endif

executable(
  'dukebuilder',
  ['src/main.cpp', 'src/desktopintegration.cpp'] + app_sources + tutorial_resources + icon_resources + windows_resources,
  cpp_args: app_cpp_args,
  dependencies: app_dependencies + renderer_dependencies + gui_entrypoint,
  win_subsystem: 'windows',
  include_directories: libduke_inc,
  install: true,
  install_tag: 'runtime',
)

install_data('packaging/dukebuilder.desktop',
  install_dir: get_option('datadir') / 'applications', install_tag: 'runtime')
if host_machine.system() == 'linux'
  foreach size : ['16', '32', '48', '64', '128', '256']
    icon_size = size + 'x' + size
    install_data('icons/icon-' + icon_size + '.png',
      rename: 'dukebuilder.png',
      install_dir: get_option('datadir') / 'icons/hicolor' / icon_size / 'apps',
      install_tag: 'runtime')
  endforeach
endif

previewcamera_moc = qt6_module.compile_moc(sources: 'tests/unit/previewcamera_test.cpp')
previewcamera_test = executable('previewcamera-test',
  ['tests/unit/previewcamera_test.cpp', previewcamera_moc, 'src/previewcamera.cpp', 'src/mapdocument.cpp', 'src/mapsave.cpp'],
  include_directories: [include_directories('src'), libduke_inc],
  dependencies: qt_dependencies + [libduke, qt_test])
test('previewcamera', previewcamera_test, suite: ['unit'])

walltexturealignment_moc = qt6_module.compile_moc(sources: 'tests/unit/walltexturealignment_test.cpp')
walltexturealignment_test = executable('walltexturealignment-test',
  ['tests/unit/walltexturealignment_test.cpp', walltexturealignment_moc, 'src/walltexturealignment.cpp', 'src/mapdocument.cpp'],
  include_directories: include_directories('src'),
  dependencies: qt_dependencies + [qt_test])
test('walltexturealignment', walltexturealignment_test, suite: ['unit'])

# Exercise the real menus and document lifecycle without a desktop or game data.
mainwindow_moc = qt6_module.compile_moc(headers: 'tests/integration/mainwindow_test.h')
mainwindow_test = executable('mainwindow-test',
  ['tests/integration/mainwindow_test.cpp', 'tests/integration/autosave_test.cpp',
   'tests/integration/mapeditor_persistence_test.cpp', 'tests/integration/mapview3d_integration_test.cpp',
   mainwindow_moc] + app_sources + tutorial_resources + icon_resources,
  cpp_args: grp_test_args,
  include_directories: gui_test_includes,
  dependencies: grp_test_dependencies + renderer_dependencies + [qt_test])
# Windows runners can lose Qt Test console output. Keep a second copy in the CI log artifact.
mainwindow_args = []
if host_machine.system() == 'windows'
  mainwindow_args = ['-o', '-,txt', '-o', 'meson-logs/mainwindow-qt.txt,txt']
endif
test('mainwindow', mainwindow_test, suite: ['integration', 'gui', 'persistence'],
  args: mainwindow_args, env: gui_test_environment, timeout: 90)

# Optional manual GPU smoke test: pass a DUKE3D.GRP path on a desktop display.
executable('view3d-smoke',
  ['tests/system/view3d_smoke.cpp'] + app_sources + tutorial_resources,
  cpp_args: app_cpp_args,
  include_directories: [include_directories('src'), libduke_inc],
  dependencies: app_dependencies + renderer_dependencies + [qt_test])

recovery_moc = qt6_module.compile_moc(sources: 'tests/integration/recovery_test.cpp')
recovery_test = executable('recovery-test',
  ['tests/integration/recovery_test.cpp', recovery_moc, 'src/recovery.cpp', 'src/mapdocument.cpp'],
  include_directories: include_directories('src'),
  dependencies: qt_dependencies + [qt_test])
test('recovery', recovery_test, suite: ['integration', 'persistence'])

spritelotags_moc = qt6_module.compile_moc(sources: 'tests/unit/spritelotags_test.cpp')
spritelotags_test = executable('spritelotags-test', 'tests/unit/spritelotags_test.cpp', spritelotags_moc,
  include_directories: include_directories('src'),
  dependencies: qt_dependencies + [qt_test])
test('spritelotags', spritelotags_test, suite: ['unit'])

tutorial_resource_moc = qt6_module.compile_moc(sources: 'tests/integration/tutorial_resource_test.cpp')
tutorial_resource_test = executable('tutorial-resource-test',
  ['tests/integration/tutorial_resource_test.cpp'] + tutorial_resource_moc + tutorial_resources + icon_resources,
  cpp_args: image_format_cpp_args,
  dependencies: image_format_dependencies + [qt_test])
test('tutorial-resource', tutorial_resource_test, suite: ['integration'])

python = import('python').find_installation('python3')
test('windows-installer', python, suite: ['system'], args: files('tests/system/windows_installer_test.py'))

if host_machine.system() == 'linux'
  desktopintegration_moc = qt6_module.compile_moc(sources: 'tests/system/desktopintegration_test.cpp')
  desktopintegration_test = executable('desktopintegration-test',
    ['tests/system/desktopintegration_test.cpp', desktopintegration_moc, 'src/desktopintegration.cpp'],
    include_directories: include_directories('src'), dependencies: qt_dependencies + [qt_test])
  test('desktopintegration', desktopintegration_test, suite: ['system'])
endif

prefab_moc = qt6_module.compile_moc(sources: 'tests/integration/prefab_test.cpp')
prefab_test = executable('prefab-test',
  ['tests/integration/prefab_test.cpp', prefab_moc, prefab_resources, 'src/prefab.cpp', 'src/prefabzip.cpp',
   'src/effectchannels.cpp', 'src/mapdocument.cpp', 'src/mapsave.cpp'],
  include_directories: [include_directories('src'), libduke_inc],
  dependencies: app_dependencies + [qt_test])
test('prefab', prefab_test, suite: ['integration', 'persistence'],
  env: {'PREFAB_PYTHON': python.full_path()})
