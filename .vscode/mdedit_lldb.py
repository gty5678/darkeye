"""Keep handled MicroTeX errors from interrupting MdEdit's debugger."""

import lldb


def stop_on_exception(frame, bp_location, internal_dict):
    in_microtex = False
    for caller in frame.GetThread():
        name = caller.GetFunctionName() or ""
        if name.startswith("renderMarkdown("):
            # The renderer catches formula errors and preserves the Markdown.
            return not in_microtex
        if name.startswith("tex::"):
            in_microtex = True
    return True


def __lldb_init_module(debugger, internal_dict):
    for breakpoint in debugger.GetSelectedTarget().breakpoint_iter():
        description = lldb.SBStream()
        breakpoint.GetDescription(description)
        if "Exception breakpoint" in (description.GetData() or ""):
            breakpoint.SetScriptCallbackFunction(__name__ + ".stop_on_exception")
