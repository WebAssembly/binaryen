# Copyright 2016 WebAssembly Community Group participants
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

import os
import shutil
import subprocess

from . import shared, support
from .shared import print_heading


def run_one_pass_test(t, stdout=None):
    basename = os.path.basename(t)
    # windows has some failures that need to be investigated:
    # * ttf tests have different outputs - order of execution of params?
    # * dwarf tests print windows slashes instead of unix
    if ('translate-to-fuzz' in basename or 'dwarf' in basename) and \
       shared.skip_if_on_windows('fuzz translation tests'):
        return
    print('..', basename, file=stdout)
    binary = basename.endswith('.wasm')
    base = basename.replace('.wast', '').replace('.wasm', '')
    passname = base
    passes_file = os.path.join(shared.get_test_dir('passes'), passname + '.passes')
    if os.path.exists(passes_file):
        passname = open(passes_file).read().strip()
    passes = [p for p in passname.split('_') if p != 'noprint']
    opts = [('--' + p if not p.startswith('O') and p != 'g' else '-' + p) for p in passes]
    actual = ''
    split_wast = f'split_{base}.wast'
    try:
        for module, asserts in support.split_wast(t):
            assert len(asserts) == 0
            support.write_wast(split_wast, module)
            cmd = shared.WASM_OPT + opts + [split_wast, '-q']
            if 'noprint' not in basename:
                cmd.append('--print')
            curr = support.run_command(cmd, stdout=stdout)
            actual += curr
            # also check debug mode output is valid
            debugged = support.run_command(cmd + ['--debug'], stderr=subprocess.PIPE, stdout=stdout)
            shared.fail_if_not_contained(actual, debugged)

            # also check pass-debug mode
            # ignore stderr, as the pass-debug output is very verbose in CI
            pass_debug = support.run_command(cmd, stderr=subprocess.PIPE, stdout=stdout, env=shared.pass_debug_env())
            shared.fail_if_not_identical(curr, pass_debug)

        expected_file = os.path.join(shared.get_test_dir('passes'), base + ('.bin' if binary else '') + '.txt')
        shared.fail_if_not_identical_to_file(actual, expected_file)

        if 'emit-js-wrapper' in basename:
            with open('a.js') as actual_wrapper:
                shared.fail_if_not_identical_to_file(actual_wrapper.read(), t + '.js')
        if 'emit-spec-wrapper' in basename:
            with open('a.wat') as actual_wrapper:
                shared.fail_if_not_identical_to_file(actual_wrapper.read(), t + '.wat')
    finally:
        shared.delete_from_orbit(split_wast)


def run_one_print_test(t, stdout=None):
    print('..', os.path.basename(t), file=stdout)
    wasm = os.path.basename(t).replace('.wast', '')
    cmd = shared.WASM_OPT + [t, '--print', '-all']
    print('    ', ' '.join(cmd), file=stdout)
    proc = subprocess.run(cmd, capture_output=True, text=True)
    expected_file = os.path.join(shared.get_test_dir('print'), wasm + '.txt')
    shared.fail_if_not_identical_to_file(proc.stdout, expected_file)
    cmd = shared.WASM_OPT + [os.path.join(shared.get_test_dir('print'), t), '--print-minified', '-all']
    print('    ', ' '.join(cmd), file=stdout)
    proc = subprocess.run(cmd, capture_output=True, text=True)
    shared.fail_if_not_identical(proc.stdout.strip(), open(os.path.join(shared.get_test_dir('print'), wasm + '.minified.txt')).read().strip())


def test_wasm_opt():
    print_heading('checking wasm-opt -o notation...')

    for extra_args in [[], ['--no-validation']]:
        wast = os.path.join(shared.options.binaryen_test, 'hello_world.wat')
        shared.delete_from_orbit('a.wat')
        out = 'a.wat'
        cmd = shared.WASM_OPT + [wast, '-o', out, '-S', '-q'] + extra_args
        support.run_command(cmd)
        shared.fail_if_not_identical_to_file(open(out).read(), wast)

    print_heading('checking wasm-opt binary reading/writing...')

    shutil.copyfile(os.path.join(shared.options.binaryen_test, 'hello_world.wat'), 'a.wat')
    shared.delete_from_orbit('a.wasm')
    shared.delete_from_orbit('b.wast')
    support.run_command(shared.WASM_OPT + ['a.wat', '-o', 'a.wasm', '-q'])
    assert open('a.wasm', 'rb').read()[0] == 0, 'we emit binary by default'
    support.run_command(shared.WASM_OPT + ['a.wasm', '-o', 'b.wast', '-S', '-q'])
    assert open('b.wast', 'rb').read()[0] != 0, 'we emit text with -S'

    print_heading('checking wasm-opt passes...')
    passes_tests = shared.get_tests(shared.get_test_dir('passes'), ['.wast', '.wasm'])
    shared.run_parallel_tests(run_one_pass_test, passes_tests)

    print_heading('checking wasm-opt parsing & printing...')
    print_tests = shared.get_tests(shared.get_test_dir('print'), ['.wast'])
    shared.run_parallel_tests(run_one_print_test, print_tests)


def update_wasm_opt_tests():
    print_heading('updating wasm-opt -o notation...')
    wast = os.path.join(shared.options.binaryen_test, 'hello_world.wat')
    cmd = shared.WASM_OPT + [wast, '-o', 'a.wast', '-S']
    support.run_command(cmd)
    open(wast, 'w').write(open('a.wast').read())

    print_heading('updating wasm-opt parsing & printing...')
    for t in shared.get_tests(shared.get_test_dir('print'), ['.wast']):
        print('..', os.path.basename(t))
        wasm = t.removesuffix('.wast')
        cmd = shared.WASM_OPT + [t, '--print', '-all']
        print('    ', ' '.join(cmd))
        actual = subprocess.check_output(cmd)
        print(cmd, actual)
        with open(wasm + '.txt', 'wb') as o:
            o.write(actual)
        cmd = shared.WASM_OPT + [t, '--print-minified', '-all']
        print('    ', ' '.join(cmd))
        actual = subprocess.check_output(cmd)
        with open(wasm + '.minified.txt', 'wb') as o:
            o.write(actual)

    print_heading('updating wasm-opt passes...')
    for t in shared.get_tests(shared.get_test_dir('passes'), ['.wast', '.wasm']):
        basename = os.path.basename(t)
        print('..', basename)
        # windows has some failures that need to be investigated:
        # * ttf tests have different outputs - order of execution of params?
        # * dwarf tests print windows slashes instead of unix
        if ('translate-to-fuzz' in basename or 'dwarf' in basename) and \
           shared.skip_if_on_windows('fuzz translation tests'):
            continue
        binary = basename.endswith('.wasm')
        base = basename.replace('.wast', '').replace('.wasm', '')
        passname = base
        passes_file = os.path.join(shared.get_test_dir('passes'), passname + '.passes')
        if os.path.exists(passes_file):
            passname = open(passes_file).read().strip()
        passes = [p for p in passname.split('_') if p != 'noprint']
        opts = [('--' + p if not p.startswith('O') and p != 'g' else '-' + p) for p in passes]
        actual = ''
        for module, asserts in support.split_wast(t):
            assert len(asserts) == 0
            support.write_wast('split.wast', module)
            cmd = shared.WASM_OPT + opts + ['split.wast']
            if 'noprint' not in basename:
                cmd.append('--print')
            actual += support.run_command(cmd)
        with open(os.path.join(shared.options.binaryen_test, 'passes', base + ('.bin' if binary else '') + '.txt'), 'w') as o:
            o.write(actual)
        if 'emit-js-wrapper' in basename:
            with open('a.js') as i:
                with open(t + '.js', 'w') as o:
                    o.write(i.read())
        if 'emit-spec-wrapper' in basename:
            with open('a.wat') as i:
                with open(t + '.wat', 'w') as o:
                    o.write(i.read())
