/*
 * Stream Wi-Fi video to a browser on the PC.
 * Works on the XIAO ESP32S3 Sense and the AI Thinker ESP32-CAM; the camera pins are chosen
 * automatically from the board selected in the Arduino IDE.
 *
 * Usage:
 *   1. wifi_secrets.h here is a link to ../full_anchor/wifi_secrets.h, so the camera joins the same
 *      network (sandbox370, WPA2 password) and reports to the same server as the shark's Nano.
 *      If the link is missing, recreate it:  ln -s ../full_anchor/wifi_secrets.h XIAO_Cam_Stream/
 *   2. Arduino IDE, depending on the board:
 *      XIAO:      board "XIAO_ESP32S3", Tools -> PSRAM "OPI PSRAM"
 *      ESP32-CAM: board "AI Thinker ESP32-CAM" (PSRAM is already on, there is no menu for it)
 *      esp32 boards package 3.3.x is known to work. (4.0.0 broke the old eduroam login; untested
 *      with a plain password network.)
 *   3. After uploading, the web app shows the video once server.py hears from the camera.
 *      The Serial Monitor (115200) also prints the camera's own page address.
 *
 *   http://<IP>/          web page (live video)
 *   http://<IP>:81/stream raw MJPEG stream (for VLC / OBS / Python OpenCV)
 *   http://<IP>/capture   take one JPG
 *
 * Every ANNOUNCE_INTERVAL ms it sends "cam,http://<IP>:81/stream" to server.py (UDP port 8000),
 * which passes it on to the web app.
 */

#include "esp_camera.h"
#include <WiFi.h>
#include "wifi_secrets.h"   // SECRET_SSID / SECRET_PASS / SECRET_SERVER_IP; gitignored
#include <WiFiUdp.h>
#include "esp_http_server.h"

// Wi-Fi and server: shared with full_anchor through wifi_secrets.h (not committed)
const char *WIFI_SSID = SECRET_SSID;
const char *WIFI_PASS = SECRET_PASS;
IPAddress serverIp(SECRET_SERVER_IP);  // the laptop running server.py
const int SERVER_PORT = 8000;
const unsigned long ANNOUNCE_INTERVAL = 2000;
WiFiUDP udp;

#if CONFIG_IDF_TARGET_ESP32S3
// XIAO ESP32S3 Sense camera pins (from Seeed's camera_pins.h)
#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM  10
#define SIOD_GPIO_NUM  40
#define SIOC_GPIO_NUM  39
#define Y9_GPIO_NUM    48
#define Y8_GPIO_NUM    11
#define Y7_GPIO_NUM    12
#define Y6_GPIO_NUM    14
#define Y5_GPIO_NUM    16
#define Y4_GPIO_NUM    18
#define Y3_GPIO_NUM    17
#define Y2_GPIO_NUM    15
#define VSYNC_GPIO_NUM 38
#define HREF_GPIO_NUM  47
#define PCLK_GPIO_NUM  13

#define LED_PIN 21  // onboard user LED (lit when LOW)

#elif CONFIG_IDF_TARGET_ESP32
// AI Thinker ESP32-CAM camera pins (from Espressif's camera_pins.h)
#define PWDN_GPIO_NUM  32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM  0
#define SIOD_GPIO_NUM  26
#define SIOC_GPIO_NUM  27
#define Y9_GPIO_NUM    35
#define Y8_GPIO_NUM    34
#define Y7_GPIO_NUM    39
#define Y6_GPIO_NUM    36
#define Y5_GPIO_NUM    21
#define Y4_GPIO_NUM    19
#define Y3_GPIO_NUM    18
#define Y2_GPIO_NUM    5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM  23
#define PCLK_GPIO_NUM  22

#define LED_PIN 33  // small red LED on the back (lit when LOW); the bright flash LED is pin 4

#else
#error "Select XIAO_ESP32S3 or AI Thinker ESP32-CAM in Tools -> Board"
#endif

static httpd_handle_t web_httpd = NULL;     // port 80: web page + capture
static httpd_handle_t stream_httpd = NULL;  // port 81: video stream
static framesize_t maxFrameSize;            // biggest resolution the video buffers have room for

#define PART_BOUNDARY "123456789000000000000987654321"
static const char *STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char *STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char *STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

// ---------- Web page ----------
static const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Shark Cam</title>
<style>
 body{margin:0;min-height:100vh;display:flex;flex-direction:column;align-items:center;justify-content:center;
      background:#111;color:#ccc;font-family:sans-serif}
 .frame{border:2px solid #444;border-radius:6px;padding:6px;background:#000}
 img{display:block;width:min(95vw,calc((100vh - 70px) * 4 / 3));height:auto}
 p{font-size:13px;margin:10px 0 0}
 a{color:#8ab;cursor:pointer}
 #panel{position:fixed;top:0;right:0;bottom:0;width:280px;overflow-y:auto;background:rgba(20,20,20,.95);
        border-left:1px solid #444;padding:14px 16px;box-sizing:border-box;font-size:13px;display:none}
 #panel.open{display:block}
 #panel h4{margin:0 0 12px;display:flex;justify-content:space-between}
 .row{display:grid;grid-template-columns:110px 1fr 34px;align-items:center;gap:6px;margin:7px 0}
 .row input[type=range],.row select{width:100%}
 .row span{text-align:right;color:#888}
 .sep{border-top:1px solid #333;margin:12px 0 4px;padding-top:8px;color:#888;font-size:11px;text-transform:uppercase}
</style></head><body>
<div class="frame"><img id="cam" alt="Camera stream"></div>
<p><a href="/capture" target="_blank">Capture</a> | <a id="gear">Settings</a></p>
<div id="panel"><h4>Camera Settings <a id="close">&times;</a></h4><div id="ctl"></div></div>
<script>
 const $ = id => document.getElementById(id);
 const url = location.protocol + '//' + location.hostname + ':81/stream';
 const cam = $('cam');
 cam.src = url;

 // keep the frame tight around the picture whatever the resolution
 function fit() {
   const w = cam.naturalWidth, h = cam.naturalHeight;
   if (w && h) cam.style.width = 'min(95vw, calc((100vh - 70px) * ' + w + ' / ' + h + '))';
 }
 setInterval(fit, 1000);

 // [var, label, type, min/options, max]
 // the numbers are framesize_t in the esp32 package's sensor.h (3.3.13); they shift between versions
 const SIZES = [[6,'QVGA 320x240'],[8,'CIF 400x296'],[9,'HVGA 480x320'],[10,'VGA 640x480'],
                [11,'SVGA 800x600'],[12,'XGA 1024x768'],[13,'HD 1280x720'],[14,'SXGA 1280x1024'],[15,'UXGA 1600x1200']];
 const CTL = [
   ['Image'],
   ['framesize','Resolution','sel',SIZES],
   ['quality','Quality','rng',10,63],
   ['brightness','Brightness','rng',-2,2],
   ['contrast','Contrast','rng',-2,2],
   ['saturation','Saturation','rng',-2,2],
   ['special_effect','Effect','sel',[[0,'None'],[1,'Negative'],[2,'Grayscale'],[3,'Red Tint'],[4,'Green Tint'],[5,'Blue Tint'],[6,'Sepia']]],
   ['hmirror','H-Mirror','chk'],
   ['vflip','V-Flip','chk'],
   ['White Balance'],
   ['awb','AWB','chk'],
   ['awb_gain','AWB Gain','chk'],
   ['wb_mode','WB Mode','sel',[[0,'Auto'],[1,'Sunny'],[2,'Cloudy'],[3,'Office'],[4,'Home']]],
   ['Exposure'],
   ['aec','AEC Sensor','chk'],
   ['aec2','AEC DSP','chk'],
   ['ae_level','AE Level','rng',-2,2],
   ['aec_value','Exposure','rng',0,1200],
   ['Gain'],
   ['agc','AGC','chk'],
   ['agc_gain','Gain','rng',0,30],
   ['gainceiling','Gain Ceiling','rng',0,6],
   ['Correction'],
   ['bpc','BPC','chk'],
   ['wpc','WPC','chk'],
   ['raw_gma','Raw GMA','chk'],
   ['lenc','Lens Correction','chk'],
   ['dcw','DCW (Downsize)','chk'],
   ['colorbar','Color Bar','chk'],
 ];
 const els = {};
 for (const c of CTL) {
   if (c.length === 1) { const d = document.createElement('div'); d.className = 'sep'; d.textContent = c[0]; $('ctl').appendChild(d); continue; }
   const [v, label, type, a, b] = c;
   const row = document.createElement('div'); row.className = 'row';
   let input, out = document.createElement('span');
   if (type === 'rng') { input = document.createElement('input'); input.type = 'range'; input.min = a; input.max = b; }
   else if (type === 'chk') { input = document.createElement('input'); input.type = 'checkbox'; }
   else { input = document.createElement('select'); for (const [val, txt] of a) input.add(new Option(txt, val)); }
   const lab = document.createElement('label'); lab.textContent = label;
   row.append(lab, input, out);
   if (type === 'rng') input.oninput = () => out.textContent = input.value;
   input.onchange = () => {
     const val = type === 'chk' ? (input.checked ? 1 : 0) : input.value;
     fetch('/control?var=' + v + '&val=' + val).then(() => setTimeout(load, 300));
   };
   els[v] = { input, out, type };
   $('ctl').appendChild(row);
 }
 function load() {
   fetch('/status').then(r => r.json()).then(st => {
     for (const v in els) {
       if (st[v] === undefined) continue;
       const e = els[v];
       if (e.type === 'chk') e.input.checked = !!st[v];
       else { e.input.value = st[v]; if (e.type === 'rng') e.out.textContent = st[v]; }
     }
     // manual exposure / gain only make sense when auto is off
     els.aec_value.input.disabled = !!st.aec;
     els.agc_gain.input.disabled = !!st.agc;
     els.gainceiling.input.disabled = !st.agc;
     els.wb_mode.input.disabled = !st.awb_gain;
   });
 }
 $('gear').onclick = () => { $('panel').classList.toggle('open'); load(); };
 $('close').onclick = () => $('panel').classList.remove('open');
</script>
</body></html>
)rawliteral";

static esp_err_t index_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, INDEX_HTML, strlen(INDEX_HTML));
}

// ---------- Single capture ----------
static esp_err_t capture_handler(httpd_req_t *req) {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");
  esp_err_t res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return res;
}

// ---------- Camera settings: read ----------
static esp_err_t status_handler(httpd_req_t *req) {
  sensor_t *s = esp_camera_sensor_get();
  char json[600];
  snprintf(json, sizeof json,
    "{\"framesize\":%u,\"quality\":%u,\"brightness\":%d,\"contrast\":%d,\"saturation\":%d,"
    "\"special_effect\":%u,\"wb_mode\":%u,\"awb\":%u,\"awb_gain\":%u,\"aec\":%u,\"aec2\":%u,"
    "\"ae_level\":%d,\"aec_value\":%u,\"agc\":%u,\"agc_gain\":%u,\"gainceiling\":%u,"
    "\"bpc\":%u,\"wpc\":%u,\"raw_gma\":%u,\"lenc\":%u,\"hmirror\":%u,\"vflip\":%u,"
    "\"dcw\":%u,\"colorbar\":%u}",
    s->status.framesize, s->status.quality, s->status.brightness, s->status.contrast, s->status.saturation,
    s->status.special_effect, s->status.wb_mode, s->status.awb, s->status.awb_gain, s->status.aec, s->status.aec2,
    s->status.ae_level, s->status.aec_value, s->status.agc, s->status.agc_gain, s->status.gainceiling,
    s->status.bpc, s->status.wpc, s->status.raw_gma, s->status.lenc, s->status.hmirror, s->status.vflip,
    s->status.dcw, s->status.colorbar);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, json, strlen(json));
}

// ---------- Camera settings: change  /control?var=brightness&val=1 ----------
static esp_err_t control_handler(httpd_req_t *req) {
  char query[64], var[32], val[16];
  if (httpd_req_get_url_query_str(req, query, sizeof query) != ESP_OK ||
      httpd_query_key_value(query, "var", var, sizeof var) != ESP_OK ||
      httpd_query_key_value(query, "val", val, sizeof val) != ESP_OK) {
    httpd_resp_send_404(req);
    return ESP_FAIL;
  }
  int v = atoi(val);
  sensor_t *s = esp_camera_sensor_get();
  int res = 0;
  if      (!strcmp(var, "framesize"))      res = v <= maxFrameSize ? s->set_framesize(s, (framesize_t)v) : -1;
  else if (!strcmp(var, "quality"))        res = s->set_quality(s, v);
  else if (!strcmp(var, "brightness"))     res = s->set_brightness(s, v);
  else if (!strcmp(var, "contrast"))       res = s->set_contrast(s, v);
  else if (!strcmp(var, "saturation"))     res = s->set_saturation(s, v);
  else if (!strcmp(var, "special_effect")) res = s->set_special_effect(s, v);
  else if (!strcmp(var, "wb_mode"))        res = s->set_wb_mode(s, v);
  else if (!strcmp(var, "awb"))            res = s->set_whitebal(s, v);
  else if (!strcmp(var, "awb_gain"))       res = s->set_awb_gain(s, v);
  else if (!strcmp(var, "aec"))            res = s->set_exposure_ctrl(s, v);
  else if (!strcmp(var, "aec2"))           res = s->set_aec2(s, v);
  else if (!strcmp(var, "ae_level"))       res = s->set_ae_level(s, v);
  else if (!strcmp(var, "aec_value"))      res = s->set_aec_value(s, v);
  else if (!strcmp(var, "agc"))            res = s->set_gain_ctrl(s, v);
  else if (!strcmp(var, "agc_gain"))       res = s->set_agc_gain(s, v);
  else if (!strcmp(var, "gainceiling"))    res = s->set_gainceiling(s, (gainceiling_t)v);
  else if (!strcmp(var, "bpc"))            res = s->set_bpc(s, v);
  else if (!strcmp(var, "wpc"))            res = s->set_wpc(s, v);
  else if (!strcmp(var, "raw_gma"))        res = s->set_raw_gma(s, v);
  else if (!strcmp(var, "lenc"))           res = s->set_lenc(s, v);
  else if (!strcmp(var, "hmirror"))        res = s->set_hmirror(s, v);
  else if (!strcmp(var, "vflip"))          res = s->set_vflip(s, v);
  else if (!strcmp(var, "dcw"))            res = s->set_dcw(s, v);
  else if (!strcmp(var, "colorbar"))       res = s->set_colorbar(s, v);
  else res = -1;

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  if (res < 0) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }
  Serial.printf("Set %s = %d\n", var, v);
  return httpd_resp_send(req, NULL, 0);
}

// ---------- MJPEG stream ----------
static esp_err_t stream_handler(httpd_req_t *req) {
  char part_buf[64];
  esp_err_t res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  if (res != ESP_OK) return res;
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  Serial.println("Stream client connected");
  while (true) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("Camera capture failed");
      res = ESP_FAIL;
      break;
    }
    size_t hlen = snprintf(part_buf, sizeof(part_buf), STREAM_PART, fb->len);
    res = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, part_buf, hlen);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
    esp_camera_fb_return(fb);
    if (res != ESP_OK) break;  // browser closed the page
  }
  Serial.println("Stream client disconnected");
  return res;
}

static void startServers() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 80;

  httpd_uri_t index_uri = {.uri = "/", .method = HTTP_GET, .handler = index_handler, .user_ctx = NULL};
  httpd_uri_t capture_uri = {.uri = "/capture", .method = HTTP_GET, .handler = capture_handler, .user_ctx = NULL};
  httpd_uri_t status_uri = {.uri = "/status", .method = HTTP_GET, .handler = status_handler, .user_ctx = NULL};
  httpd_uri_t control_uri = {.uri = "/control", .method = HTTP_GET, .handler = control_handler, .user_ctx = NULL};
  httpd_uri_t stream_uri = {.uri = "/stream", .method = HTTP_GET, .handler = stream_handler, .user_ctx = NULL};

  if (httpd_start(&web_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(web_httpd, &index_uri);
    httpd_register_uri_handler(web_httpd, &capture_uri);
    httpd_register_uri_handler(web_httpd, &status_uri);
    httpd_register_uri_handler(web_httpd, &control_uri);
  }

  // stream runs on its own server so it doesn't block the web page
  config.server_port = 81;
  config.ctrl_port += 1;
  if (httpd_start(&stream_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(stream_httpd, &stream_uri);
  }
}

static bool initCamera() {
  camera_config_t config = {};  // zeroed, because any setting left out below would otherwise be random
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.grab_mode = CAMERA_GRAB_LATEST;  // always take the newest frame for lower latency

  if (psramFound()) {
    config.frame_size = FRAMESIZE_UXGA; // allocate buffers for max resolution so it can be raised later from the page
    config.jpeg_quality = 12;           // lower = sharper (10-63)
    config.fb_count = 2;
    config.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    Serial.println("WARNING: no PSRAM detected, video limited to 400x296 (XIAO: set Tools -> PSRAM to OPI PSRAM)");
    config.frame_size = FRAMESIZE_CIF;
    config.jpeg_quality = 15;
    config.fb_count = 2;
    config.fb_location = CAMERA_FB_IN_DRAM;
  }
  maxFrameSize = config.frame_size;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed, error 0x%x (check the camera ribbon cable)\n", err);
    return false;
  }

  sensor_t *s = esp_camera_sensor_get();
  // if the image is upside down or mirrored, change this:
  s->set_vflip(s, 0);
  s->set_hmirror(s, 0);
  // default picture: small and more compressed, so the video stays smooth on a weak Wi-Fi signal
  // (640x480 was under 1 frame per second). For more detail: FRAMESIZE_VGA and quality 12.
  s->set_framesize(s, FRAMESIZE_QVGA);  // 320x240
  s->set_quality(s, 20);                // 10-63, lower = sharper
  return true;
}

// Print why the connection failed or dropped, e.g. AUTH_FAIL (wrong login) or NO_AP_FOUND
void onWifiDisconnected(arduino_event_id_t event, arduino_event_info_t info) {
  uint8_t reason = info.wifi_sta_disconnected.reason;
  Serial.printf("  disconnected, reason %u (%s)\n", reason, WiFi.disconnectReasonName((wifi_err_reason_t)reason));
}

// Blocks until connected (WPA2 with a password), retrying every 30 s.
void connectWifi() {
  while (true) {
    Serial.printf("Connecting to %s\n", WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    unsigned long start = millis();
    while (millis() - start < 30000) {
      if (WiFi.status() == WL_CONNECTED) return;
      delay(500);
    }
    Serial.println("  not connected after 30 s, retrying");
    WiFi.disconnect();
    delay(1000);
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);  // wait for serial
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);

  // why the board last restarted: BROWNOUT = supply voltage dipped, PANIC / *WDT = crash or hang
  Serial.printf("Last reset reason: %d (1 POWERON, 3 SW, 4 PANIC, 5-7 WDT, 9 BROWNOUT, 11 USB = upload / Serial Monitor)\n", (int)esp_reset_reason());

  // Wi-Fi first: the eduroam login needs memory and CPU time, so it runs before the camera starts
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // disable power save for smoother video
  WiFi.onEvent(onWifiDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  connectWifi();
  Serial.println("WiFi connected");
  digitalWrite(LED_PIN, LOW);  // LED on = connected

  if (!initCamera()) {
    while (true) delay(1000);
  }

  startServers();

  String ip = WiFi.localIP().toString();
  Serial.println("========================================");
  Serial.println("Open in browser: http://" + ip);
  Serial.println("Raw stream URL:   http://" + ip + ":81/stream");
  Serial.println("========================================");
}

// Tell server.py where the video stream is. Repeated so a restarted server or a new
// IP address after reconnecting is picked up.
void announceStream() {
  String line = "cam,http://" + WiFi.localIP().toString() + ":81/stream\n";
  udp.beginPacket(serverIp, SERVER_PORT);
  udp.write((const uint8_t *)line.c_str(), line.length());
  udp.endPacket();
}

void loop() {
  bool connected = WiFi.status() == WL_CONNECTED;  // the ESP32 reconnects by itself if it drops
  digitalWrite(LED_PIN, connected ? LOW : HIGH);   // LED on = connected
  if (connected) announceStream();
  delay(ANNOUNCE_INTERVAL);
}
