# Copyright (C) 2026 Interpretica Unipessoal Lda
tests = [ 'sibling_release', 'partial_path_loop', 'interval_overflow',
          'filter_value_type', 'filter_bytes_compare', 'session_end_type',
          'cached_interval', 'filter_shape' ]
foreach test : tests
    test_exe = test
    test_c = test + '.c'
    package_tests_c += [ test_c ]
    executable(test_exe, test_c, install: true, install_dir: package_dir,
               dependencies: test_deps)
endforeach
install_data(['package.xml'], install_dir: package_dir)
