"""Sanitize doc screenshots: replace private IP/MAC/SSID with generic values.
Input: docs/screenshots/raw/shotN.png  Output: docs/screenshots/shotN.png
Zones tuned manually; verify visually after each run."""
from PIL import Image, ImageDraw, ImageFont

RAW = "docs/screenshots/raw"
OUT = "docs/screenshots"

def font(name, size):
    return ImageFont.truetype(f"C:/Windows/Fonts/{name}.ttf", size)

IP = "192.168.1.50"
HDR = (139, 148, 158)   # web header IP color
LOG = (201, 209, 217)   # web log text color

# (box, bg_probe_xy, text, fontname, size, fg, text_xy)
JOBS = {
 "shot1.png": [
   ((18,183,320,215),(450,197),"LINKLINE","segoeuib",15,(0,0,0),(20,191)),
   ((20,398,300,419),(400,390),"[bootwatch] IP платы: "+IP,"consola",13,(20,20,20),(24,401)),
 ],
 "shot2.png": [
   ((310,12,406,33),(1100,22),IP,"segoeui",13,HDR,(316,15)),
   ((70,286,172,306),(600,296),IP,"consola",13,LOG,(72,289)),
 ],
 "shot3.png": [
   ((280,10,382,34),(500,22),IP,"segoeui",14,(60,64,67),(285,14)),
   ((310,58,406,81),(1100,69),IP,"segoeui",13,HDR,(316,62)),
 ],
 "shot4.png": [
   ((310,12,406,34),(1080,22),IP,"segoeui",13,HDR,(316,15)),
 ],
 "shot5.png": [
   ((280,10,382,34),(500,22),IP,"segoeui",14,(60,64,67),(285,14)),
   ((310,58,406,81),(1100,69),IP,"segoeui",13,HDR,(316,62)),
   ((212,697,348,717),(700,706),"aa:bb:cc:dd:ee:ff)","consola",13,LOG,(214,700)),
   ((294,802,425,822),(700,810),"SSID=MyHomeWiFi","consola",13,LOG,(296,805)),
 ],
 "shot6.png": [],
}

for name, ops in JOBS.items():
    im = Image.open(f"{RAW}/{name}").convert("RGB")
    d = ImageDraw.Draw(im)
    for box, probe, text, fn, size, fg, txy in ops:
        bg = im.getpixel(probe)
        d.rectangle(box, fill=bg)
        if text == "LINKLINE":
            f1 = font(fn, size)
            label = "Страница платы: "
            d.text(txy, label, font=f1, fill=fg)
            w = d.textlength(label, font=f1)
            url = f"http://{IP}/"
            ux = txy[0] + w
            d.text((ux, txy[1]), url, font=f1, fill=(0, 0, 238))
            uw = d.textlength(url, font=f1)
            d.line((ux, txy[1]+19, ux+uw, txy[1]+19), fill=(0, 0, 238))
        else:
            d.text(txy, text, font=font(fn, size), fill=fg)
    im.save(f"{OUT}/{name}")
    print(name, "ok")
