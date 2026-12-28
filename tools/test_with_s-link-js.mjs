// ホスト側ライブラリ s-link-js を、模擬環境で動かしたファームウェアにつないで確かめる。
//
//   node tools/test_with_s-link-js.mjs <sim の実行ファイル> [s-link-js の場所]
//
// ライブラリが、探索 → 機器の情報 → チャンネル一覧 → 読み書き、までを行えることを見る。
// 結果は JSON で標準出力に 1 行で出す（tests/test_with_hosts.py が読む）。
import { spawn } from 'node:child_process'
import { createInterface } from 'node:readline'
import { pathToFileURL } from 'node:url'
import path from 'node:path'

const simPath = process.argv[2]
const lib = path.resolve(process.argv[3] || path.join(import.meta.dirname, '../../s-link-js'))
const { SLink } = await import(pathToFileURL(path.join(lib, 'src/s-link.js')).href)

// --- 模擬環境との 1 行ずつのやりとり -------------------------------------------
const sim = spawn(simPath, ['m5sticks3'], { stdio: ['pipe', 'pipe', 'inherit'] })
const waiting = []
createInterface({ input: sim.stdout }).on('line', line => waiting.shift()(line))
const call = line => new Promise(resolve => {
    waiting.push(resolve)
    sim.stdin.write(line + '\n')
})
const hex = bytes => Array.from(bytes).map(b => b.toString(16).padStart(2, '0')).join(' ')
const unhex = text => Uint8Array.from(text.trim() ? text.trim().split(/\s+/).map(h => parseInt(h, 16)) : [])

// --- ライブラリに渡す MIDI ポート ----------------------------------------------
const input = { id: 'in', name: 'M5StickS3 S-LiNK', open: async () => {}, close: async () => {}, ondata: null }
const output = {
    id: 'out', name: 'M5StickS3 S-LiNK', open: async () => {}, close: async () => {},
    send: bytes => {
        call('send ' + hex(bytes)).then(reply => {
            const data = unhex(reply)
            if (data.length && input.ondata) input.ondata(data)
        })
    },
}

await call('set analog 0 1650')
await call('set button 0 1')
await call('set accel 0 0 1')
await call('set battery 3987')

const slink = await SLink.open({ ports: { inputs: () => [input], outputs: () => [output], onchange: null }, statusPollMs: 0 })
const devices = await slink.discover()
if (devices.length !== 1) {
    console.log(JSON.stringify({ error: '機器が見つからない' }))
    process.exit(1)
}
const device = devices[0]
const result = {
    modelId: device.modelId, deviceId: device.deviceId, firmwareVersion: device.firmwareVersion,
    channels: [], values: {},
}
for (const ch of device.channels) {
    result.channels.push(`${ch.name}@${ch.port}:${ch.portName}:${ch.access}:${ch.placement}:${ch.status ?? ''}`)
    if (ch.access === 'read') result.values[`${ch.name}@${ch.port}`] = await ch.read()
}
const find = (name, port) => device.channels.find(c => c.name === name && c.port === port)
result.electrical = await find('DIGITAL_IN_PU', 1).electrical()
await call('log')
await find('SERVO', 0).write(90)
await find('LEVEL', 1).write(50)
result.driven = await call('log')
result.roleConflict = await find('ANALOG_IN', 0).read().then(() => 'no error', e => e.name + ':' + (e.code ?? e.message))
await find('SERVO', 0).release()
result.released = await call('log')
result.afterRelease = await find('DIGITAL_IN', 0).read()

sim.stdin.end()
// パイプへの出力は、書き終わってから終了する
process.stdout.write(JSON.stringify(result) + '\n', () => process.exit(0))
