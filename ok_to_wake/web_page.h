#pragma once
// Settings page served at http://oktowake.local (or http://192.168.4.1 in setup mode).
// %NAME% placeholders are filled in by the firmware.

static const char PAGE_HTML[] PROGMEM = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Ok to wake</title>
<style>
body{font-family:-apple-system,system-ui,sans-serif;background:#111;color:#eee;max-width:440px;margin:0 auto;padding:16px}
h1{font-size:22px;margin:4px 0 2px}.sub{color:#999;margin:0 0 16px;font-size:14px}
fieldset{border:1px solid #333;border-radius:10px;margin:0 0 14px;padding:10px 12px}
legend{color:#aaa;font-size:13px;padding:0 4px}
label{display:flex;justify-content:space-between;align-items:center;margin:8px 0;gap:10px}
input,select{background:#222;color:#eee;border:1px solid #444;border-radius:6px;padding:6px;font-size:16px}
input[type=number]{width:70px}input[type=text],input[type=password]{width:180px}
button{background:#2d6a3e;color:#fff;border:0;border-radius:8px;padding:10px 14px;font-size:16px;margin:4px 4px 4px 0}
button.alt{background:#333}.dot{display:inline-block;width:12px;height:12px;border-radius:6px;margin-right:6px;vertical-align:middle}
.note{color:#888;font-size:13px}
</style></head><body>
<h1>Ok to wake</h1>
<p class="sub">Now <b>%NOW%</b> &middot; %STATE% &middot; %BATT%</p>

<form method="post" action="/save" onsubmit="document.getElementById('ep').value=Math.floor(Date.now()/1000)">
<fieldset><legend>Wake times</legend>
<label>Mon&ndash;Fri green at <input type="time" name="wakeWd" value="%WAKEWD%" step="300"></label>
<label>Sat&ndash;Sun green at <input type="time" name="wakeWe" value="%WAKEWE%" step="300"></label>
<label>Moon comes on at <input type="time" name="bed" value="%BED%" step="300"></label>
</fieldset>

<fieldset><legend>Colors</legend>
<p class="note"><span class="dot" style="background:#ff4a00"></span>Moon: stay in bed &nbsp;
<span class="dot" style="background:#ffc000"></span>Almost &nbsp;
<span class="dot" style="background:#00d24a"></span>Ok to get up</p>
<label>Yellow starts (min before) <input type="number" name="almost" min="0" max="60" value="%ALMOST%"></label>
<label>Green stays on (min) <input type="number" name="green" min="5" max="240" value="%GREEN%"></label>
<label>Shrinking ring (last min) <input type="number" name="ring" min="0" max="240" value="%RING%"></label>
<label>Night brightness: the number from the brightness test (1&ndash;60) <input type="number" name="nightBri" min="1" max="60" value="%NIGHTBRI%"></label>
<label>Green brightness (1&ndash;10) <input type="number" name="wakeLvl" min="1" max="10" value="%WAKELVL%"></label>
</fieldset>

<fieldset><legend>Nap</legend>
<label>Nap length (min) <input type="number" name="nap" min="15" max="240" value="%NAP%"></label>
</fieldset>

<fieldset><legend>Wi-Fi and time</legend>
<label>Network <input type="text" name="ssid" value="%SSID%" autocapitalize="off"></label>
<label>Password <input type="password" name="pass" placeholder="(unchanged)"></label>
<label>Time zone <input type="text" name="tz" value="%TZ%"></label>
<p class="note">Time zone is a POSIX string; the default is New York. Wi-Fi: %WIFI%</p>
</fieldset>
<input type="hidden" name="epoch" id="ep" value="0">
<button type="submit">Save</button>
</form>

<fieldset><legend>Try it</legend>
<form method="post" action="/action" style="display:inline"><input type="hidden" name="do" value="nap"><button>Start nap</button></form>
<form method="post" action="/action" style="display:inline"><input type="hidden" name="do" value="napoff"><button class="alt">End nap</button></form><br>
<form method="post" action="/action" style="display:inline"><input type="hidden" name="do" value="pv_night"><button class="alt">Preview moon</button></form>
<form method="post" action="/action" style="display:inline"><input type="hidden" name="do" value="pv_almost"><button class="alt">Preview yellow</button></form>
<form method="post" action="/action" style="display:inline"><input type="hidden" name="do" value="pv_wake"><button class="alt">Preview green</button></form>
<form method="post" action="/action" style="display:inline"><input type="hidden" name="do" value="brighttest"><button class="alt">Night brightness test (1 min)</button></form>
<form method="post" action="/action" style="display:inline"><input type="hidden" name="do" value="demo"><button class="alt">Play a whole day in 2 minutes</button></form>
<p class="note">Previews last 15 seconds. The 2-minute demo runs 6 PM to 6 PM on the real screen, then goes back to the real time.
Sensor readings: <a href="/status" style="color:#8bd">/status</a></p>
</fieldset>
</body></html>)HTML";
