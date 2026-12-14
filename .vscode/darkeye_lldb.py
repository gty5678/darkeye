"""Keep CoreAudio's handled stale-object notification from pausing Darkeye."""

def stop_on_exception(frame, bp_location, internal_dict):
    # CoreAudio catches its own !obj exception in this listener. Match the
    # direct throw site so exceptions from application callbacks still stop.
    if frame.GetFunctionName() != "__cxa_throw":
        return True
    caller = frame.GetThread().GetFrameAtIndex(1)
    return not (
        caller.GetSymbol().GetName() == "HALC_Object_PropertyListener"
        and caller.GetModule().GetFileSpec().GetFilename() == "CoreAudio"
    )


def __lldb_init_module(debugger, internal_dict):
    # Use CodeLLDB's existing C++ exception breakpoint only when enabled.
    for breakpoint in debugger.GetSelectedTarget().breakpoint_iter():
        if breakpoint.MatchesName("cpp_exception"):
            breakpoint.SetScriptCallbackFunction(__name__ + ".stop_on_exception")
