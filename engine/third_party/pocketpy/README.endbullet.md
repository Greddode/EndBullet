# pocketpy in EndBullet

[pocketpy](https://github.com/pocketpy/pocketpy) 2.2.1 (commit 1f8d1cc), MIT: `src`, `include/pocketpy` and `LICENSE`, unchanged
but for what is marked `EndBullet` in the files:

- `callbacks.onbudget`, `py_setbudget`, `py_getbudget`: a count of instructions, for the limits on scripts and to stop
  endless loops (`ceval.c`)
- `callbacks.importhook`: the engine finds the modules (`ModuleSystem.c`)
- `py_setstacklimit`: calls nested through C raise `RecursionError` instead of overflowing the C stack (`vm.h`, `vm.c`,
  `StackOps.c`)
- `py_freevm`: frees one of the 16 interpreters (`GlobalSetup.c`)
- `PK_MAX_MODULE_PATH_LEN` can be set from CMake (`config.h`)
- `a, b = value` takes anything that can be iterated, not only lists and tuples (`ceval.c`)
- A class with more than one base is a `SyntaxError` instead of losing the others (`compiler.c`)
- A generator counts as running while it runs, so that one that was cut short cannot be entered again (`generator.c`)
- `time_ns` with MinGW's old C runtime (`time.c`)
- Three functions of `object.c` are not `PK_INLINE`: Visual Studio could not link them
