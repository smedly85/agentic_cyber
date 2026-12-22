tables = []
foreach family : ['5gs', 'eps']
    tables += custom_target('tables-' + family,
        output : 'tables-' + family + '.inc',
        input : 'gen_tables.py',
        command : [python3, '@INPUT@', meson.project_source_root(), family, '@OUTPUT@'],
        depend_files : files('../lib/nas/' + family + '/support/nas-message.py',
                             '../lib/nas/' + family + '/decoder.c',
                             '../lib/nas/' + family + '/encoder.c'))
endforeach

executable('nas',
    sources : ['nas.c', 'family_5gs.c', 'family_eps.c'] + tables,
    dependencies : [libnas_5gs_dep, libnas_eps_dep],
    install : true)
