import os
import random
import subprocess
import tempfile

from scripts.test import shared

from . import utils


class FuzzHashMemoryTest(utils.BinaryenTestCase):
    # Test memory hashing. We should emit a memory and calls to hash it.
    # Testing this deterministically is fragile as the fuzzer evolves, so
    # instead generate up to 100 random modules and verify at least one calls
    # $hashMemory. Statistically, the chance of a flake is negligible.
    def test_hash_memory(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            temp_dat = os.path.join(temp_dir, 'temp.dat')
            for _ in range(100):
                with open(temp_dat, 'wb') as f:
                    f.write(random.randbytes(4096))

                args = ['-ttf', temp_dat, '-all', '--print']
                wat = shared.run_process(shared.WASM_OPT + args,
                                         stdout=subprocess.PIPE).stdout

                if '(call $hashMemory)' in wat:
                    self.assertIn('(memory ', wat)
                    return

        self.fail('Expected calls to $hashMemory in at least one module')
