const express = require('express');
const cors    = require('cors');
const fs      = require('fs');
const path    = require('path');

const app      = express();
const PORT     = process.env.PORT || 3001;
const DEVICE   = '/dev/rc522';
const FRONTEND = path.join(__dirname, '..', 'frontend', 'dist');

app.use(cors());
app.use(express.json());

/* Hilfsfunktion: Befehl an /dev/rc522 schreiben, dann lesen */
function rc522(command = null) {
    return new Promise((resolve, reject) => {
        try {
            if (command) {
                fs.writeFileSync(DEVICE, command);
            }
            const result = fs.readFileSync(DEVICE, 'utf8').trim();
            if (result.startsWith('ERROR:')) {
                reject(new Error(result.replace('ERROR: ', '')));
            } else {
                resolve(result);
            }
        } catch (err) {
            reject(new Error('Gerät nicht erreichbar: ' + err.message));
        }
    });
}

/* GET /api/uid — UID lesen */
app.get('/api/uid', async (req, res) => {
    try {
        const result = await rc522('UID');
        // "UID: E3:E1:95:79" -> { uid: "E3:E1:95:79" }
        const uid = result.replace('UID: ', '');
        res.json({ uid });
    } catch (err) {
        res.status(500).json({ error: err.message });
    }
});

/* GET /api/read/:block — Block lesen */
app.get('/api/read/:block', async (req, res) => {
    const block = parseInt(req.params.block);
    if (isNaN(block) || block < 1 || block > 62 || block % 4 === 3) {
        return res.status(400).json({ error: 'Ungültige Blocknummer (1-62, kein Sektor-Trailer)' });
    }
    try {
        const result = await rc522(`READ ${block}`);
        // "UID: XX:XX:XX:XX  Block4: AA BB CC ..."
        const [uidPart, blockPart] = result.split('  ');
        const uid  = uidPart.replace('UID: ', '');
        const data = blockPart.replace(`Block${block}: `, '');
        res.json({ uid, block, data });
    } catch (err) {
        res.status(500).json({ error: err.message });
    }
});

/* POST /api/write/:block — Block schreiben
 * Body: { data: "48656C6C6F..." }  (32 Hex-Zeichen)
 */
app.post('/api/write/:block', async (req, res) => {
    const block = parseInt(req.params.block);
    if (isNaN(block) || block < 1 || block > 62 || block % 4 === 3) {
        return res.status(400).json({ error: 'Ungültige Blocknummer (1-62, kein Sektor-Trailer)' });
    }
    const { data } = req.body;
    if (!data || !/^[0-9A-Fa-f]{32}$/.test(data)) {
        return res.status(400).json({ error: 'data muss genau 32 Hex-Zeichen sein' });
    }
    try {
        const result = await rc522(`WRITE ${block} ${data.toUpperCase()}`);
        res.json({ ok: true, message: result });
    } catch (err) {
        res.status(500).json({ error: err.message });
    }
});

/* React Frontend ausliefern */
app.use(express.static(FRONTEND));
app.get('*', (req, res) => {
    res.sendFile(path.join(FRONTEND, 'index.html'));
});

app.listen(PORT, '0.0.0.0', () => {
    console.log(`RC522 Backend + Frontend läuft auf http://0.0.0.0:${PORT}`);
});
