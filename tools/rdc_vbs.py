# burnout-nx (2026-11-25): the vertex and index buffer bindings of chosen draws of a RenderDoc capture, with their byte
# offsets and sizes (run inside qrenderdoc; tools/rdc_run.ps1 sets the environment), to see whether a draw's buffers
# cover the vertices it fetches.
#   RDC_IN = capture, RDC_OUT = folder for vbs.txt, RDC_EVENTS = "e1,e2,..."
# For each event: the draw's index count, index offset, base vertex; each bound vertex buffer (resource, offset, stride,
# bound size, the buffer's whole size); the index buffer; the vertex inputs (buffer slot, offset, format).
import os
import traceback

import renderdoc as rd

IN = os.environ.get("RDC_IN")
OUT = os.environ.get("RDC_OUT")
EVENTS = [int(e) for e in os.environ.get("RDC_EVENTS", "").split(",") if e.strip()]
log = open(os.path.join(OUT, "vbs.txt"), "w")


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
    actions = {a.eventId: a for a in flatten(controller.GetRootActions(), [])}
    sizes = {b.resourceId: b.length for b in controller.GetBuffers()}
    for ev in EVENTS:
        controller.SetFrameEvent(ev, True)
        a = actions.get(ev)
        st = controller.GetPipelineState()
        say("event", ev, "indices", a.numIndices if a else "?", "indexOffset", a.indexOffset if a else "?",
            "baseVertex", a.baseVertex if a else "?")
        for i, vb in enumerate(st.GetVBuffers()):
            if vb.resourceId == rd.ResourceId.Null():
                continue
            say("   vb%d" % i, int(vb.resourceId), "offset", vb.byteOffset, "stride", vb.byteStride, "bound", vb.byteSize,
                "buffer", sizes.get(vb.resourceId, "?"))
        ib = st.GetIBuffer()
        if ib.resourceId != rd.ResourceId.Null():
            say("   ib", int(ib.resourceId), "offset", ib.byteOffset, "stride", ib.byteStride, "bound", ib.byteSize,
                "buffer", sizes.get(ib.resourceId, "?"))
            if a and ib.byteStride in (2, 4):
                first = ib.byteOffset + a.indexOffset * ib.byteStride
                data = controller.GetBufferData(ib.resourceId, first, 48 * ib.byteStride)
                fmt = "<%d%s" % (len(data) // ib.byteStride, "H" if ib.byteStride == 2 else "I")
                import struct
                say("   first indices", list(struct.unpack(fmt, data)))
        for attr in st.GetVertexInputs():
            if attr.used:
                say("   input", attr.name, "slot", attr.vertexBuffer, "offset", attr.byteOffset, attr.format.Name(),
                    "perInstance" if attr.perInstance else "")
    say("done")
except Exception:
    say("ERROR", traceback.format_exc())
log.close()
controller = None
import sys
sys.exit(0)
