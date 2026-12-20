#!/usr/bin/env python3
"""Compile exact legacy/default bounds and explicit capacity selections."""
import os
import json
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
CASES=(
    (['RISC_RUNTIME_PROVIDER_CAPACITY=27'],None),
    (['RISC_RUNTIME_PROVIDER_CAPACITY=30','RISC_PROVIDER_CAPACITY=31'],None),
    (['RISC_RUNTIME_PROVIDER_CAPACITY=30','RISC_PROVIDER_CAPACITY=30'],(28,30,46)),
    (['RISC_INSTALLED_APP_CAPACITY=32','RISC_RUNTIME_PROVIDER_CAPACITY=28'],None),
    (['RISC_INSTALLED_APP_CAPACITY=32','RISC_RUNTIME_PROVIDER_CAPACITY=29'],(32,29,45)),
    ([],(28,28,44)),
    (['ESP_PLATFORM'],(19,17,32)),
    (['ESP_PLATFORM','RISC_PAIRED_BANKS'],(28,28,44)),
    (['ESP_PLATFORM','RISC_RUNTIME_METADATA_PSRAM'],(28,28,44)),
    (['RISC_RUNTIME_PROVIDER_CAPACITY=28'],(28,28,44)),
    (['ESP_PLATFORM','RISC_PAIRED_BANKS','RISC_RUNTIME_PROVIDER_CAPACITY=28'],(28,28,44)),
    (['ESP_PLATFORM','RISC_RUNTIME_METADATA_PSRAM','RISC_RUNTIME_PROVIDER_CAPACITY=28'],(28,28,44)),
    (['RISC_RUNTIME_PROVIDER_CAPACITY=48'],(28,48,64)),
    (['RISC_RUNTIME_PROVIDER_CAPACITY=1'],None),
    (['RISC_RUNTIME_PROVIDER_CAPACITY=0'],None),
    (['RISC_RUNTIME_PROVIDER_CAPACITY=49'],None),
    (['RISC_RUNTIME_PROVIDER_CAPACITY=-1'],None),
    (['ESP_PLATFORM','RISC_RUNTIME_PROVIDER_CAPACITY=28'],None),
)

def main():
    with tempfile.TemporaryDirectory(prefix='risc-capacity-') as folder:
        root=Path(folder);source=root/'case.cpp'
        for defines,expected in CASES:
            checks='' if expected is None else '\n'.join(
                f'static_assert(RiscLimits::{name}=={value},"{name} changed");'
                for name,value in zip(('Apps','Providers','Grants'),expected))
            source.write_text('#include "runtime/RuntimeLimits.h"\n'+checks+'\nint main(){}\n')
            p=subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-Wall','-Wextra','-Werror',
                              '-I'+str(ROOT/'src'),*['-D'+d for d in defines],str(source),'-o',str(root/'case')],
                             text=True,capture_output=True)
            if bool(p.returncode)!=(expected is None):
                raise AssertionError(f'{defines}: unexpected compile result\n{p.stderr}')
        # Link the production definition, retaining only the selected witness.
        binary=root/'proof'
        source.write_text('int main(){}\n')
        subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-ffunction-sections','-fdata-sections',
                        '-Wl,--gc-sections','-Wl,-u,risc_runtime_provider_capacity','-DRISC_RUNTIME_PROVIDER_CAPACITY=31',
                        *['-I'+str(ROOT/p) for p in ('src','sdk/app','sdk/driver','sdk/hardware','lib/ArduinoJson/src','test/drivers/stubs')],
                        str(ROOT/'src/bootstrap/Runtime.cpp'),str(source),'-o',str(binary)],check=True)
        witness=json.loads(subprocess.check_output(['python3',str(ROOT/'scripts/runtime_capacity.py'),str(binary)]))
        assert (witness['providers'],witness['grants'])==(31,47),witness
        print(f'{len(CASES)} Runtime capacity configurations passed; default bounds unchanged.')
if __name__=='__main__':main()
