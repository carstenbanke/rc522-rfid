import { useState } from 'react'
import './App.css'

const API = '/api'

/* Hex-String "48 65 6C 6C 6F" → lesbarer Text "Hello........." */
function hexToText(hexStr) {
  return hexStr.split(' ').map(h => {
    const code = parseInt(h, 16)
    return code >= 32 && code <= 126 ? String.fromCharCode(code) : '·'
  }).join('')
}

/* Text → Hex-String mit 00-Padding auf 16 Byte */
function textToHex(text) {
  const bytes = Array.from(text.slice(0, 16)).map(c =>
    c.charCodeAt(0).toString(16).padStart(2, '0').toUpperCase()
  )
  while (bytes.length < 16) bytes.push('00')
  return bytes.join('')
}

function App() {
  const [uid, setUid]               = useState(null)
  const [readBlock, setReadBlock]   = useState('1')
  const [readResult, setReadResult] = useState(null)
  const [writeBlock, setWriteBlock] = useState('1')
  const [writeText, setWriteText]   = useState('')
  const [writeResult, setWriteResult] = useState(null)
  const [loading, setLoading]       = useState({})

  function setLoad(key, val) {
    setLoading(prev => ({ ...prev, [key]: val }))
  }

  const writeHexPreview = writeText ? textToHex(writeText) : ''

  /* UID lesen */
  async function handleReadUID() {
    setLoad('uid', true)
    setUid(null)
    try {
      const res  = await fetch(`${API}/uid`)
      const json = await res.json()
      if (!res.ok) throw new Error(json.error)
      setUid(json.uid)
    } catch (err) {
      setUid('Error: ' + err.message)
    } finally {
      setLoad('uid', false)
    }
  }

  /* Block lesen */
  async function handleRead() {
    setLoad('read', true)
    setReadResult(null)
    try {
      const res  = await fetch(`${API}/read/${readBlock}`)
      const json = await res.json()
      if (!res.ok) throw new Error(json.error)
      setReadResult(json)
    } catch (err) {
      setReadResult({ error: err.message })
    } finally {
      setLoad('read', false)
    }
  }

  /* Block schreiben */
  async function handleWrite() {
    if (!writeText) {
      setWriteResult({ error: 'Bitte Text eingeben' })
      return
    }
    setLoad('write', true)
    setWriteResult(null)
    try {
      const res  = await fetch(`${API}/write/${writeBlock}`, {
        method:  'POST',
        headers: { 'Content-Type': 'application/json' },
        body:    JSON.stringify({ data: writeHexPreview }),
      })
      const json = await res.json()
      if (!res.ok) throw new Error(json.error)
      setWriteResult({ ok: json.message })
    } catch (err) {
      setWriteResult({ error: err.message })
    } finally {
      setLoad('write', false)
    }
  }

  return (
    <div className="app">
      <header>
        <div className="header-icon">📡</div>
        <h1>RC522 RFID</h1>
        <p className="subtitle">Raspberry Pi Kernel Treiber Interface</p>
      </header>

      <main>

        {/* UID */}
        <section className="card">
          <h2>UID lesen</h2>
          <p className="description">Eindeutige Karten-ID auslesen (keine Authentifizierung nötig)</p>
          <button
            className="btn btn-primary"
            onClick={handleReadUID}
            disabled={loading.uid}
          >
            {loading.uid ? 'Lese...' : '🔍 UID lesen'}
          </button>
          {uid && (
            <div className={`result ${uid.startsWith('Error') ? 'error' : ''}`}>
              {uid.startsWith('Error')
                ? uid
                : <><span className="label">UID:</span> <span className="mono">{uid}</span></>}
            </div>
          )}
        </section>

        {/* Block lesen */}
        <section className="card">
          <h2>Block lesen</h2>
          <p className="description">MIFARE-Datenblock auslesen (Standard-Key: FF FF FF FF FF FF)</p>
          <div className="input-row">
            <label>Block</label>
            <input
              type="number"
              min="1"
              max="62"
              value={readBlock}
              onChange={e => setReadBlock(e.target.value)}
              className="input-small"
            />
          </div>
          <button
            className="btn btn-secondary"
            onClick={handleRead}
            disabled={loading.read}
          >
            {loading.read ? 'Lese...' : '📖 Block lesen'}
          </button>
          {readResult && (
            <div className={`result ${readResult.error ? 'error' : ''}`}>
              {readResult.error ? (
                `Error: ${readResult.error}`
              ) : (
                <>
                  <div><span className="label">UID:</span> <span className="mono">{readResult.uid}</span></div>
                  <div className="data-row">
                    <span className="label">Hex:</span>
                    <span className="mono">{readResult.data}</span>
                  </div>
                  <div className="data-row">
                    <span className="label">Text:</span>
                    <span className="mono text-plain">{hexToText(readResult.data)}</span>
                  </div>
                </>
              )}
            </div>
          )}
        </section>

        {/* Block schreiben */}
        <section className="card">
          <h2>Block schreiben</h2>
          <p className="description">Text eingeben (max. 16 Zeichen) — wird als 16 Byte auf die Karte geschrieben</p>
          <div className="input-row">
            <label>Block</label>
            <input
              type="number"
              min="1"
              max="62"
              value={writeBlock}
              onChange={e => setWriteBlock(e.target.value)}
              className="input-small"
            />
          </div>
          <div className="input-row">
            <label>Text</label>
            <input
              type="text"
              placeholder="z.B. Carsten"
              value={writeText}
              onChange={e => setWriteText(e.target.value.slice(0, 16))}
              className="input-hex"
              maxLength={16}
            />
            <span className="char-count">{writeText.length}/16</span>
          </div>
          {writeText && (
            <div className="hex-preview">
              <span className="label">Hex:</span>
              <span className="mono">{writeHexPreview.match(/.{2}/g).join(' ')}</span>
            </div>
          )}
          <button
            className="btn btn-danger"
            onClick={handleWrite}
            disabled={loading.write || !writeText}
          >
            {loading.write ? 'Schreibe...' : '✏️ Block schreiben'}
          </button>
          {writeResult && (
            <div className={`result ${writeResult.error ? 'error' : 'success'}`}>
              {writeResult.error ? `Error: ${writeResult.error}` : `✓ ${writeResult.ok}`}
            </div>
          )}
        </section>

      </main>

      <footer>
        <p>RC522 RFID Kernel Treiber · Raspberry Pi · <span className="mono">/dev/rc522</span></p>
      </footer>
    </div>
  )
}

export default App
