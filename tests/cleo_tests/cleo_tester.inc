
const VAR_TEST_INDEX = 0
const VAR_BEFORE_EACH = 1
const VAR_AFTER_EACH = 2
const VAR_SPEC = 3
const VAR_ASSERT_INDEX = 4
const VAR_COMPAT = 5

const CLEO5_COMPAT = 0x05000000
const CLEO4_COMPAT = 0x04040000
const DEFAULT_COMPAT = CLEO5_COMPAT

jump @_cleo_tester_skip_fns

/// registers new test suite (collection of unit tests)
/// use it(...) for individual unit tests
function test(suite_name: string, callback: int)
    debug_on

    int suite_name_buf = get_label_pointer @_cleo_tester_test_name
    string_format {result} suite_name_buf {format} "%s" {args} suite_name // used in an it trace
    trace "" // separator
    trace "Testing %s" suite_name

    _cleo_tester_write_var(VAR_BEFORE_EACH, @_cleo_tester_stub)
    _cleo_tester_write_var(VAR_AFTER_EACH, @_cleo_tester_stub)
    _cleo_tester_write_var(VAR_TEST_INDEX, 1)
    cleo_call callback
end

/// registers new unit test in a test suite
/// use assert_*(...) to validate result
function it(spec_name: string, callback: int)
    _run_with_compat_mode(spec_name, callback, DEFAULT_COMPAT)
    _run_with_compat_mode(spec_name, callback, CLEO4_COMPAT)
    _increment_test_index()
end

/// registers new unit test in a test suite - runs in CS4 mode
/// use assert_*(...) to validate result
function it_cs4(spec_name: string, callback: int)
    _run_with_compat_mode(spec_name, callback, CLEO4_COMPAT)
    _increment_test_index()
end

/// registers new unit test in a test suite - runs in CLEO5 mode
/// use assert_*(...) to validate result
function it_cs5(spec_name: string, callback: int)
    _run_with_compat_mode(spec_name, callback, CLEO5_COMPAT)
    _increment_test_index()
end

/// skips unit test in a test suite
function xit(spec_name: string, callback: int)
    int index = _cleo_tester_read_var(VAR_TEST_INDEX)
    trace "Skipping test #%d %s" index spec_name
    index++
    _cleo_tester_write_var(VAR_TEST_INDEX, index)
end

/// skips unit test in a test suite
function xit_cs4(spec_name: string, callback: int)
    xit(spec_name, callback)
end

/// skips unit test in a test suite
function xit_cs5(spec_name: string, callback: int)
    xit(spec_name, callback)
end

/// Creates a child thread at `label` and waits until it stops running.
/// The returned struct is still valid if the script was suspended; 0 if it could not be created.
function CreateStoppedScript(label: int): optional int
    int child = 0
    if child = CreateCustomScriptFromLabel(label)
    then
        while is_script_running child
            wait {time} 0
        end

        // a script that ended on its own stays 'valid' until the queue is drained, so give
        // DeleteWaitingScripts a frame - after that, 'still valid' means 'parked by CLEO'
        wait {time} 0
        return child
    end

    trace "~r~CreateStoppedScript: can't create a child thread for the label"
    return
end

/// registers a callback that runs before each unit test (test setup)
function before_each(callback: int)
    _cleo_tester_write_var(VAR_BEFORE_EACH, callback)
end

/// registers a callback that runs after each unit test (test teardown)
function after_each(callback: int)
    _cleo_tester_write_var(VAR_AFTER_EACH, callback)
end

function _cleo_tester_read_var(index: int): int
    int buf = get_label_pointer @_cleo_tester_shared_vars
    index *= 4
    int value = read_memory_with_offset {address} buf {offset} index {size} 4
    return value
end

function _cleo_tester_write_var(index: int, value: int)
    int buf = get_label_pointer @_cleo_tester_shared_vars
    index *= 4
    write_memory_with_offset {address} buf {offset} index {size} 4 {value} value
end

/// registers new unit test in a test suite
/// use assert_*(...) to validate result
function _run_with_compat_mode(spec_name: string, callback: int, compat: int)
    int index = _cleo_tester_read_var(VAR_TEST_INDEX)
    _cleo_tester_write_var(VAR_COMPAT, compat)

    int spec_name_buf = get_label_pointer @_cleo_tester_spec_name
    string_format {result} spec_name_buf {format} "%s" {args} spec_name // used in a failed assert
    int test_name = get_label_pointer @_cleo_tester_test_name

    if compat == DEFAULT_COMPAT
    then
        trace "~s~Test #%d %s" index spec_name
    else
        trace "~s~Test #%d %s - COMPAT MODE %p" index spec_name compat
    end

    wait 0
    _cleo_tester_write_var(VAR_SPEC, callback)
    _cleo_tester_write_var(VAR_ASSERT_INDEX, 0)

    _cleo_log_free_counter() // clear any leftovers
    run_spec()
    _cleo_log_free_counter() // auto-free counters created by this spec

    //trace "~g~~h~~h~Test #%d PASSED" index
    return

    function run_spec
        // this function should use 0 local variables

        inject_offset(@_cleo_tester_before_each, VAR_BEFORE_EACH)
        inject_offset(@_cleo_tester_after_each, VAR_AFTER_EACH)
        inject_offset(@_cleo_tester_run, VAR_SPEC)

        :_cleo_tester_before_each
        gosub @_cleo_tester_stub

        _set_current_script_compat()
        :_cleo_tester_run
        cleo_call @_cleo_tester_stub {numParams} 32 {params} 0@ 1@ 2@ 3@ 4@ 5@ 6@ 7@ 8@ 9@ 10@ 11@ 12@ 13@ 14@ 15@ 16@ 17@ 18@ 19@ 20@ 21@ 22@ 23@ 24@ 25@ 26@ 27@ 28@ 29@ 30@ 31@
        _restore_current_script_compat()

        :_cleo_tester_after_each
        gosub @_cleo_tester_stub
    end

    // self-patch script code with new gosub/call offset
    function inject_offset(label: int, var_index: int)
        int function_offset = _cleo_tester_read_var(var_index)
        int location = get_label_pointer label
        write_memory_with_offset {address} location {offset - opcode + datatype} 3 {size} 4 {value} function_offset
    end
end

function _increment_test_index()
    int index = _cleo_tester_read_var(VAR_TEST_INDEX)
    index++
    _cleo_tester_write_var(VAR_TEST_INDEX, index)
end

function _set_current_script_compat_to(compat: int)
    int lib, proc, ver
    if
        lib = load_dynamic_library "root:\CLEO.asi"
    then
        if
            proc = get_dynamic_library_procedure "_CLEO_SetScriptVersion@8" {library} lib
        then
            int cur_script = get_this_script_struct
            call_function {address} proc {numParams} 2 {pop} 0 {funcParams} compat cur_script
        else
            trace "Can't find SetScriptVersion in CLEO.asi"
            breakpoint
        end

        free_dynamic_library lib
    else
        trace "Can't load CLEO.asi"
        breakpoint
    end
end

function _set_current_script_compat
    int compat = _cleo_tester_read_var(VAR_COMPAT)
    _set_current_script_compat_to(compat)
end

function _restore_current_script_compat
    _set_current_script_compat_to(DEFAULT_COMPAT)
end

:_cleo_tester_stub
return

:_cleo_tester_shared_vars
hex
    00(24) // 6 variables
end
:_cleo_tester_test_name
hex
    00(256)
end
:_cleo_tester_spec_name
hex
    00(256)
end

{$INCLUDE_ONCE cleo_exports.inc}
{$INCLUDE_ONCE cleo_log.inc}
{$INCLUDE_ONCE cleo_asserts.inc}

:_cleo_tester_skip_fns
