import { useCallback, useEffect, useRef, useState } from 'react'

// server.py's WebSocket port, on whichever machine served this page
const WS_URL = `ws://${window.location.hostname}:8001`

// Connects to server.py and calls onLine(text) for every line the Arduino sends.
// Reconnects automatically if the server restarts.
// Returns whether it's connected, and send(text) for sending a line to server.py.
export function useArduinoSocket(onLine) {
  const [connected, setConnected] = useState(false)
  const onLineRef = useRef(onLine)
  const wsRef = useRef(null)

  useEffect(() => {
    onLineRef.current = onLine
  })

  useEffect(() => {
    let ws
    let retryTimer
    let stopped = false

    function connect() {
      ws = new WebSocket(WS_URL)
      wsRef.current = ws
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

  const send = useCallback((text) => {
    if (wsRef.current?.readyState === WebSocket.OPEN) wsRef.current.send(text)
  }, [])

  return { connected, send }
}
