# Build of the vendored Open5GS v2.8.0 NAS libraries and the nas driver (nas
# reference). Not upstream's top-level meson.build: it defines only what the
# vendored lib/*/meson.build files read, then adds driver/.
project('open5gs-nas', 'c',
    version : '2.8.0',
    license : 'AGPL-3.0-or-later',
    meson_version : '>= 0.55.0',
    default_options : [
        'warning_level=1',
        'c_std=gnu89',
    ],
)

libogslib_version = '2.8.0'
prefix = get_option('prefix')
cc = meson.get_compiler('c')
host_system = host_machine.system()
python3 = find_program('python3')

# upstream lib/meson.build: libinc = include_directories('.') inside lib/
libinc = include_directories('lib')

subdir('lib/core')
subdir('lib/proto')
subdir('lib/crypt')
subdir('lib/ipfw')
subdir('lib/nas')
subdir('driver')
