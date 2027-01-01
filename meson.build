project('vaultmount', 'c', version: '0.2.0',
  default_options: ['c_std=gnu11', 'warning_level=2', 'buildtype=debugoptimized'])

fs = import('fs')
add_project_arguments('-D_GNU_SOURCE', '-DFUSE_USE_VERSION=314', '-D_FILE_OFFSET_BITS=64',
  '-Wno-array-parameter', '-Wno-unused-parameter', '-Wno-missing-field-initializers', language: 'c')

fuse = dependency('fuse3')
sodium = dependency('libsodium', version: '>=1.0.18')
sqlite = dependency('sqlite3')
systemd = dependency('libsystemd')
json = dependency('json-c')
threads = dependency('threads')
gtk = dependency('gtk4', version: '>=4.10', required: get_option('gui'))

inc = include_directories('src/common', 'src/daemon')
common = files('src/common/util.c', 'src/common/client.c')

# Every feature is a set of files that register themselves at start-up, so a
# feature branch only adds files. Files a branch has not added yet are skipped.
daemon_src = common
foreach f : [
    # shared base
    'main.c', 'db.c', 'crypto.c', 'server.c', 'svc_auth.c',
    # access monitoring
    'accesslog.c', 'svc_monitor.c',
    # vaults
    'vaultfs.c', 'autolock.c', 'svc_vaults.c',
    # vault files
    'svc_files.c',
    # dashboard
    'svc_dashboard.c']
  if fs.exists('src/daemon' / f)
    daemon_src += files('src/daemon' / f)
  endif
endforeach

executable('vaultmountd', daemon_src, include_directories: inc, install: true,
  dependencies: [fuse, sodium, sqlite, systemd, json, threads])

executable('vaultmount', common, 'src/cli/main.c', include_directories: inc,
  install: true, dependencies: [json])

if gtk.found()
  gui_src = common
  foreach f : ['app.c', 'ui.c', 'page_login.c', 'page_dashboard.c', 'page_vaults.c',
      'page_files.c', 'page_log.c', 'page_rules.c', 'page_profile.c', 'page_users.c']
    if fs.exists('src/gui' / f)
      gui_src += files('src/gui' / f)
    endif
  endforeach
  executable('vaultmount-gui', gui_src, include_directories: inc, install: true,
    dependencies: [gtk, json])
  install_data('data/vaultmount.desktop',
    install_dir: get_option('datadir') / 'applications')
endif

install_data('data/vaultmountd.service', install_dir: 'lib/systemd/user')

if fs.exists('tests/test_crypto.c')
  test('crypto', executable('test_crypto', 'tests/test_crypto.c', 'src/daemon/crypto.c',
    include_directories: inc, dependencies: [sodium]))
endif
if fs.exists('tests/test_log.c') and fs.exists('src/daemon/accesslog.c')
  test('access log', executable('test_log', 'tests/test_log.c', 'src/daemon/accesslog.c',
    'src/daemon/db.c', common, include_directories: inc,
    dependencies: [sodium, sqlite, json, threads]))
endif
if fs.exists('tests/mock_logind.c')
  executable('mock_logind', 'tests/mock_logind.c', dependencies: [systemd])
endif
