/* components/http_server/additions.c */

#if defined(CONFIG_USE_WIFI_MANAGER) && defined(CONFIG_USE_HTTP_SERVER)

const char* DESCRIPTION_XML_TEMPLATE =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">\n"
    "  <specVersion>\n"
    "    <major>1</major>\n"
    "    <minor>0</minor>\n"
    "  </specVersion>\n"
    "  <URLBase>http://%s/</URLBase>\n"
    "  <device>\n"
    "    <deviceType>upnp:rootdevice</deviceType>\n"
    "    <friendlyName>%s</friendlyName>\n"
    "    <manufacturer>%s</manufacturer>\n"
    "    <manufacturerURL>%s</manufacturerURL>\n"
    "    <modelDescription>%s</modelDescription>\n"
    "    <modelName>%s</modelName>\n"
    "    <modelNumber>%s</modelNumber>\n"
    "    <modelURL>%s</modelURL>\n"
    "    <serialNumber>%s</serialNumber>\n"
    "    <UDN>uuid:%s</UDN>\n"
    "    <presentationURL>/</presentationURL>\n"
    "  </device>\n"
    "  <iconList>\n"
    "    <icon>\n"
    "      <mimetype>image/png</mimetype>\n"
    "      <height>48</height>\n"
    "      <width>48</width>\n"
    "      <depth>24</depth>\n"
    "      <url>/icon48.png</url>\n"
    "    </icon>\n"
    "    <icon>\n"
    "      <mimetype>image/png</mimetype>\n"
    "      <height>120</height>\n"
    "      <width>120</width>\n"
    "      <depth>24</depth>\n"
    "      <url>/icon120.png</url>\n"
    "    </icon>\n"
    "  </iconList>\n"
    "</root>\n";


const char* CAPTIVE_PORTAL_HTML_TEMPLATE =
    "<!DOCTYPE html>"
    "<html lang='en'>"
    "<head>"
    "<meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width, initial-scale=1.0'>"
    "<title>Connect Settings | POE-Device</title>"
    "<style>"
    "body { display: flex; justify-content: center; font-family: Arial, sans-serif; background-color: #eee; padding: 1rem; text-align: center; }"
    ".wrapper { width: 18rem; border: 1px solid #999; border-radius: 1rem; background-color: aliceblue; }"
    ".form { display: flex; flex-direction: column; padding: 0 2rem; align-items: center; }"
    ".label { display: inline-block; width: 100%%; font-weight: bold; }"
    ".input { margin: 0.5rem; padding: 0.5rem; border: 1px solid #ccc; border-radius: 0.5rem; width: 100%%; text-align: center; }"
    ".button { margin: 1rem; padding: 0.5rem; border: 0; border-radius: 0.5rem; width: 100%%; height: 2.5rem; background-color: skyblue; }"
    ".info { padding: 0.5rem 1rem; color: red; }"
    "</style>"
    "</head>"
    "<body>"
    "<div class='wrapper'><h2>Connect Settings</h2>"
    "<hr />"
    "<form id='configForm' class='form' action='/saveConfig' method='POST'>"
    "<label for='devName' class='label'>Device Name:</label>"
    "<input type='text' id='devName' name='DevName' class='input' value='%s'>"
    "<label for='staSSID' class='label'>WiFi SSID:</label>"
    "<input type='text' id='staSSID' name='StaSSID' class='input' value='%s'>"
    "<label for='staPSK' class='label'>Password:</label>"
    "<input type='password' id='staPSK' name='StaPSK' class='input' value='%s'>"
    "<button type='submit' class='button'>Save</button>"
    "</form>"
    "<hr />"
    "<div id='info' class='info'>Fill in All Fields</div>"
    "</div>"
    "<script>"
    "document.getElementById('configForm').onsubmit = async function(event) {"
    "  event.preventDefault();"
    "  const devName = document.getElementById('devName').value;"
    "  const staSSID = document.getElementById('staSSID').value;"
    "  const staPSK = document.getElementById('staPSK').value;"
    "  const jsonData = JSON.stringify({ DevName: devName, StaSSID: staSSID, StaPSK: staPSK });"
    "  const res = await fetch(this.action, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: jsonData });"
    "  const infoDiv = document.getElementById('info');"
    "  infoDiv.innerText = '';"
    "  if (res.ok) {"
    "    const message = await res.text();"
    "    infoDiv.innerText = message;"
    "  } else {"
    "    infoDiv.innerText = 'Error: ' + res.statusText;"
    "  }"
    "};"
    "</script>"
    "</body>"
    "</html>";

/* ********************************************************** */
/* Интеграция содержимого файлов в прошивку */
extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

extern const unsigned char favicon_ico_start[] asm("_binary_favicon_ico_start");
extern const unsigned char favicon_ico_end[] asm("_binary_favicon_ico_end");

extern const char index_css_gz_start[] asm("_binary_index_css_gz_start");
extern const char index_css_gz_end[] asm("_binary_index_css_gz_end");

extern const char index_js_gz_start[] asm("_binary_index_js_gz_start");
extern const char index_js_gz_end[] asm("_binary_index_js_gz_end");

extern const char icon48_png_start[] asm("_binary_icon48_png_start");
extern const char icon48_png_end[] asm("_binary_icon48_png_end");

extern const char icon120_png_start[] asm("_binary_icon120_png_start");
extern const char icon120_png_end[] asm("_binary_icon120_png_end");

#endif