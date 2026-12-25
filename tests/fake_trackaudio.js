// Sends what TrackAudio sends when pilots talk, for tests\direction_finder.cpp.
//   node fake_trackaudio.js <port>
const net = require('net'), crypto = require('crypto');
const frame = (text, opcode = 1) => {
	const body = Buffer.from(text);
	const head = body.length < 126 ? [0x80 | opcode, body.length] : [0x80 | opcode, 126, body.length >> 8, body.length & 255];
	return Buffer.concat([Buffer.from(head), body]);
};
const event = (type, callsign, others = []) =>
	frame(JSON.stringify({ type, value: { callsign, pFrequencyHz: 128980000, activeTransmitters: others } }));
let visits = 0;
const server = net.createServer(socket => {
	let input = Buffer.alloc(0), open = false;
	const visit = ++visits;
	socket.on('error', () => {});
	socket.on('data', bytes => {
		input = Buffer.concat([input, bytes]);
		if (!open) {
			const text = input.toString('latin1');
			if (!text.includes('\r\n\r\n')) return;
			const key = /Sec-WebSocket-Key: (\S+)/i.exec(text)[1];
			if (Buffer.from(key, 'base64').length !== 16 || !text.startsWith('GET /ws HTTP/1.1')) return socket.destroy();
			const accept = crypto.createHash('sha1').update(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
			open = true;
			input = Buffer.alloc(0);
			// The first event in the same packet as the answer.
			socket.write(Buffer.concat([Buffer.from('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: '
				+ accept + '\r\n\r\n'), event('kRxBegin', 'BEE52F')]));
			setTimeout(() => socket.write(event('kRxBegin', 'RYR9FM', ['BEE52F', 'RYR9FM'])), 300);
			setTimeout(() => socket.write(event('kRxEnd', 'BEE52F', ['RYR9FM'])), 600);
			setTimeout(() => socket.write(frame('are you there', 9)), 800);
			setTimeout(() => visit === 1 && socket.destroy(), 1200);
			return;
		}
		if (input.length >= 19 && (input[0] & 15) === 10) {
			const mask = input.subarray(2, 6), body = input.subarray(6, 6 + (input[1] & 127)).map((byte, i) => byte ^ mask[i % 4]);
			console.log('pong: ' + body.toString());
			input = Buffer.alloc(0);
		}
	});
});
server.listen(Number(process.argv[2]), '127.0.0.1');
setTimeout(() => process.exit(0), 8000);
