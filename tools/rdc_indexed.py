# burnout-nx (2026-11-25): every indexed draw of a RenderDoc capture with few indices (RDC_MAX, default 12): its event,
# index count, index buffer binding, first indices and vertex buffer sizes (run inside qrenderdoc; tools/rdc_run.ps1 sets
# the environment). Finds small quads drawn from an index buffer, to check the indices reach the GPU as the game meant.
#   RDC_IN = capture, RDC_OUT = folder for indexed.txt, RDC_MAX = largest index count listed
import os
import struct
import traceback

import renderdoc as rd

IN = os.environ.get("RDC_IN")
OUT = os.environ.get("RDC_OUT")
MAX = int(os.environ.get("RDC_MAX", "12"))
log = open(os.path.join(OUT, "indexed.txt"), "w")


def say(*parts):
    log.write(" ".join(str(p) for p in parts) + "\n")
    log.flush()


def flatten(actions, out):
    for a in actions:
        out.append(a)
        flatten(a.children, out)
    return out


try:
    cap = rd.OpenCaptureFile()
    if cap.OpenFile(IN, "", None) != rd.ResultCode.Succeeded:
        raise RuntimeError("open file")
    result = cap.OpenCapture(rd.ReplayOptions(), None)
    status, controller = result if isinstance(result, tuple) else (rd.ResultCode.Succeeded, result)
    n = 0
    for a in flatten(controller.GetRootActions(), []):
        if not (a.flags & rd.ActionFlags.Drawcall) or not (a.flags & rd.ActionFlags.Indexed) or a.numIndices > MAX:
            continue
        controller.SetFrameEvent(a.eventId, True)
        st = controller.GetPipelineState()
        ib = st.GetIBuffer()
        first = []
        if ib.resourceId != rd.ResourceId.Null() and ib.byteStride in (2, 4):
            at = ib.byteOffset + a.indexOffset * ib.byteStride
            data = controller.GetBufferData(ib.resourceId, at, a.numIndices * ib.byteStride)
            first = list(struct.unpack("<%d%s" % (len(data) // ib.byteStride, "H" if ib.byteStride == 2 else "I"), data))
        vbs = [(i, vb.byteStride, vb.byteSize) for i, vb in enumerate(st.GetVBuffers()) if vb.resourceId != rd.ResourceId.Null()]
        say("event", a.eventId, "indices", a.numIndices, "first", first, "vbs (slot, stride, bound)", vbs)
        n += 1
    say("indexed draws listed:", n)
    controller.Shutdown()
    cap.Shutdown()
    say("done")
except Exception:
    say("ERROR", traceback.format_exc())
log.close()
os._exit(0)
