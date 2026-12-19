"""Check the Garden filter queue and build a local native-pixel wipe viewer."""
import argparse
import json
from pathlib import Path
import numpy as np

parser = argparse.ArgumentParser()
parser.add_argument("--enamel", action="store_true")
prefix = "enamel_" if parser.parse_args().enamel else ""
root = Path("images/filter")
modes = ["bilinear", "trilinear", "anisotropic"]
data, report = {}, {}
# Gap between the terracotta dogs and copper vessel, away from gold trim.
crop = np.s_[1970:2050, 1570:1840]
for mode in modes:
    info = json.loads((root/f"{prefix}{mode}.json").read_text())
    assert info["checks"]["all_ok"] and not info["build"]["fast_math"]
    scene = (root/f"{prefix}{mode}.vx").read_text().replace(f'textureFilter = "{mode}"', '')
    if not data:
        common, config = scene, info["config"]
    assert scene == common and info["config"] == config
    assert info["counters"]["ray_primary"] == 3840*2160*192
    rgb = np.load(root/f"{prefix}{mode}.npy", mmap_mode="r")
    assert rgb.shape == (2160,3840,3) and rgb.dtype == np.float64 and np.isfinite(rgb).all()
    data[mode] = rgb
    y = rgb[crop] @ [.2126, .7152, .0722]
    report[mode] = dict(seconds=info["timings_sec"]["total"],
                        peak_gib=info["process"]["peak_rss_bytes"]/2**30,
                        mean_luminance=y.mean(),
                        horizontal_rms=np.sqrt(np.mean(np.diff(y,axis=1)**2)),
                        vertical_rms=np.sqrt(np.mean(np.diff(y,axis=0)**2)),
                        crop_mae_vs_bilinear=np.abs(rgb[crop]-data["bilinear"][crop]).mean())
(root/f"{prefix}metrics.json").write_text(json.dumps(report,indent=2))
print(json.dumps(report,indent=2))
(root/f"{prefix}index.html").write_text("""<!doctype html><meta charset="utf-8">
<title>Garden Antiquities · Texture filtering</title>
<style>body{background:#111820;color:#f1f4f7;font:16px system-ui;margin:2%}
a{color:#99d5de}select,button{font:inherit}main{position:relative;overflow:hidden}
img{display:block;width:100%}#b{position:absolute;inset:0}input{width:40%}
.detail img{width:3840px;position:absolute;left:calc(50% - 1700px);top:-1560px}
.detail{height:600px}section{margin:14px 0}</style>
<h1>Garden Antiquities · Texture filtering</h1>
<p>3840 × 2160 · 192 samples · HDR daylight · 8 scattering orders</p>
<section><select id="left" aria-label="Left mode"></select>
<input type="range" id="wipe" aria-label="Split" value="50">
<select id="right" aria-label="Right mode"></select>
<button id="zoom">Floor at 1:1</button></section>
<main><img id="a" alt="Left render"><img id="b" alt="Right render"></main>
<footer></footer>
<script>
const el=id=>document.getElementById(id), main=document.querySelector('main');
const modes=['bilinear','trilinear','anisotropic'].map(s=>'PREFIX'+s);
function draw(){
 el('a').src=el('left').value+'.png';el('b').src=el('right').value+'.png';
 split();
}
function split(){
 const w=main.clientWidth*el('wipe').value/100;
 el('b').style.clipPath='inset(0 0 0 '+(w-el('b').offsetLeft)+'px)';
}
for(const name of modes){
 for(const id of ['left','right']) el(id).add(new Option(name,name));
 document.querySelector('footer').innerHTML+='<p>'+name+' · <a href="'+name+'.png">4K PNG</a> · <a href="'+name+'.npy">Raw RGB64</a></p>';
}
el('left').value='PREFIXtrilinear';el('right').value='PREFIXanisotropic';
el('left').onchange=el('right').onchange=draw;
el('wipe').oninput=window.onresize=split;
el('zoom').onclick=()=>{el('zoom').textContent=main.classList.toggle('detail')?'Full frame':'Floor at 1:1';split()};
draw();
</script>""".replace("PREFIX",prefix))
