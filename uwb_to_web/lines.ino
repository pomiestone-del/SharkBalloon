// Reading newline-terminated lines from a stream. LineBuffer is defined in uwb_to_web.ino.

// Read characters from `in` into `buf` until a line is complete.
// Returns true when buf.text holds a whole line (line ending removed); call again for the next one.
// Returns false once `in` has nothing more to read; a half-finished line stays in `buf` for next time.
// Works with anything that reads like a stream: Serial, Serial1, or the WiFi client.
bool readLine(Stream& in, LineBuffer& buf) {
  while (in.available()) {
    char c = in.read();
    if (c == '\n' || c == '\r') {
      if (buf.len > 0) {  // skip empty lines (e.g. the \n after a \r)
        buf.text[buf.len] = '\0';
        buf.len = 0;  // start fresh next call; text keeps this line until then
        return true;
      }
    } else if (buf.len < sizeof(buf.text) - 1) {  // leave room for the '\0'; drop extra chars
      buf.text[buf.len++] = c;
    }
  }
  return false;
}
