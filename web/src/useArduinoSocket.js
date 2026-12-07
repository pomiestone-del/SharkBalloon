import { useEffect, useRef, useState } from 'react'

// server.py's WebSocket port, on whichever machine served this page
const WS_URL = `ws://${window.location.hostname}:8001`

// Connects to server.py and calls onLine(text) for every line the Arduino sends.
// Reconnects automatically if the server restarts. Returns whether it's connected.
export function useArduinoSocket(onLine) {
  const [connected, setConnected] = useState(false)
  const onLineRef = useRef(onLine)

  useEffect(() => {
    onLineRef.current = onLine
  })

  useEffect(() => {
    let ws
    let retryTimer
    let stopped = false

    function connect() {
      ws = new WebSocket(WS_URL)
      ws.onopen = () => setConnected(true)
      ws.onmessage = (event) => onLineRef.current(event.data)
      ws.onclose = () => {
        setConnected(false)
        if (!stopped) retryTimer = setTimeout(connect, 2000)
      }
    }

    connect()
    return () => {
      stopped = true
      clearTimeout(retryTimer)
      ws.close()
    }
  }, [])

  return connected
}
