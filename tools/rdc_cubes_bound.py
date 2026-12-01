# burnout-nx (2026-11-29): the reflection cube path of a RenderDoc capture (run inside qrenderdoc; tools/rdc_run.ps1
# sets the environment). Lists every texture with six or more layers or a cube flag, the events that write it (copy or
# render) with the destination subresource of each copy, each layer's byte range at the end of the frame window, and
# then every draw in RDC_FIRST..RDC_LAST whose pixel shader has such a texture (or any texture RDC_WATCH names) bound,
# with the view type and the layer each view starts at. Writes cubes.txt.
import os
import traceback

import renderdoc as rd

IN = os.environ.get("RDC_IN")
OUT = os.environ.get("RDC_OUT")
FIRST = int(os.environ.get("RDC_FIRST", "0"))
LAST = int(os.environ.get("RDC_LAST", "1000000000"))
WATCH = {int(x) for x in os.environ.get("RDC_WATCH", "").split(",") if x.strip()}
log = open(os.path.join(OUT, "cubes.txt"), "w")


def say(*parts):
    log.write(" ".join(str(p) for p in parts) + "\n")
    log.flush()


def walk(actions):
    for a in actions:
        yield a
        for c in walk(a.children):
            yield c


try:
    cap = rd.OpenCaptureFile()
    if cap.OpenFile(IN, "", None) != rd.ResultCode.Succeeded:
        raise RuntimeError("open file")
    result = cap.OpenCapture(rd.ReplayOptions(), None)
    status, controller = result if isinstance(result, tuple) else (rd.ResultCode.Succeeded, result)
    textures = {int(t.resourceId): t for t in controller.GetTextures()}
    cubes = {}
    for rid, t in textures.items():
        if t.arraysize >= 6 or t.cubemap or rid in WATCH:
            cubes[rid] = t
    say("textures", len(textures), "layered/cube", len(cubes))
    for rid, t in sorted(cubes.items()):
        uses = controller.GetUsage(t.resourceId)
        writes = [(u.eventId, str(u.usage).split(".")[-1]) for u in uses
                  if any(k in str(u.usage) for k in ("CopyDst", "ColorTarget", "ResolveDst", "Clear"))]
        reads = [u.eventId for u in uses if "Resource" in str(u.usage)]
        say("tex %d %dx%d layers %d cube %s mips %d %s type %s writes %d reads %d" % (
            rid, t.width, t.height, t.arraysize, t.cubemap, t.mips, t.format.Name(), t.type,
            len(writes), len(reads)))
        say("   writes", writes[:24])
        say("   reads", reads[:24])
    actions = list(walk(controller.GetRootActions()))
    # copies whose destination is one of the layered textures: which layer they land in
    for a in actions:
        if a.eventId < FIRST or a.eventId > LAST:
            continue
        if not (a.flags & rd.ActionFlags.Copy):
            continue
        if int(a.copyDestination) in cubes:
            sub = a.copyDestinationSubresource
            say("copy e%d src %d -> %d mip %d slice %d" % (a.eventId, int(a.copySource), int(a.copyDestination),
                                                             sub.mip, sub.slice))
    end = min(LAST, actions[-1].eventId)
    controller.SetFrameEvent(end, True)
    for rid, t in sorted(cubes.items()):
        for layer in range(min(t.arraysize, 6)):
            try:
                lo, hi = controller.GetMinMax(t.resourceId, rd.Subresource(0, layer, 0), rd.CompType.Typeless)
                say("tex %d layer %d at e%d min %s max %s" % (rid, layer, end, ["%.3g" % v for v in lo.floatValue[:4]],
                                                            ["%.3g" % v for v in hi.floatValue[:4]]))
            except Exception as e:
                say("tex %d layer %d ? %s" % (rid, layer, e))
    # draws that read a layered texture
    shown = 0
    for a in actions:
        if a.eventId < FIRST or a.eventId > LAST or not (a.flags & rd.ActionFlags.Drawcall):
            continue
        controller.SetFrameEvent(a.eventId, False)
        st = controller.GetPipelineState()
        hits = []
        for stage in (rd.ShaderStage.Vertex, rd.ShaderStage.Pixel):
            try:
                for used in st.GetReadOnlyResources(stage, False):
                    d = used.descriptor
                    r = int(d.resource)
                    if r in cubes:
                        hits.append("%s slot %s tex %d viewtype %s firstSlice %s numSlices %s" % (
                            "vs" if stage == rd.ShaderStage.Vertex else "ps", getattr(used.access, "index", "?"), r,
                            getattr(d, "textureType", "?"), getattr(d, "firstSlice", "?"), getattr(d, "numSlices", "?")))
            except Exception as e:
                hits.append("? %s" % e)
        if hits:
            ps = st.GetShader(rd.ShaderStage.Pixel)
            vs = st.GetShader(rd.ShaderStage.Vertex)
            refl = st.GetShaderReflection(rd.ShaderStage.Pixel)
            name = refl.debugInfo.files[0].filename if refl and len(refl.debugInfo.files) else ""
            say("draw e%d %s vs %d ps %d %s" % (a.eventId, a.GetName(controller.GetStructuredFile()), int(vs), int(ps),
                                               name))
            for h in hits:
                say("   ", h)
            shown += 1
            if shown > 400:
                break
    controller.Shutdown()
    cap.Shutdown()
    say("done")
except Exception:
    say("ERROR", traceback.format_exc())
log.close()
os._exit(0)
