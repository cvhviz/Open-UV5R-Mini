/* The BLE backend's serial link on the PC (src/platform/jl_sdk/bt_le.c with the real GATT server and pairing, a pretend controller):
 * a burst of packets between two ticks is kept whole, and the connection is asked to be fast while much goes over it and slow after;
 * and the check of received packets: the counter is put right after one that came twice or never; and BT_SendStart (the
 * picture's and the sound's lines) sends only on a credit, also after a second without one, while BT_Send still does; and
 * BT_Send on a link that gives no credits back gives up after SEND_WAIT_MS in one pass of the main loop, clearing the watchdog;
 * the line after one it cut short starts with CR LF; and BTLE_SendAll (a programming session's replies) waits up to 2 s.
 *
 *   gcc -std=c11 -DBT_LE_ENABLE=1 -DENABLE_BT_LE=1 -Isrc -Wno-attributes -o build/btrate_host tests/btrate_host.c src/bt/gatt.c src/bt/smp.c && build/btrate_host */
#include <stdio.h>
#include <string.h>
#include "platform/jl_sdk/bt_le.c"

static uint32_t now;
static unsigned req_fast, req_slow, frees, got, sent, wd;
static uint32_t step;                    /* ms that one turn of the controller takes (BT_Send's wait), 0: none */
static bool full;                        /* the controller keeps every credit: as if it were full */
static uint32_t back_at;                 /* then all of them come back at this time (the controller's run loop), 0: never */
static int bad;
static uint8_t last[256];
static uint8_t note[20];                 /* the last notification's value */
static int note_n;
static unsigned crlf;                    /* notifications that were CR LF alone */

uint32_t SYSTEM_Ms(void) { return now; }
void SYSTEM_WatchdogClear(void) { wd++; }
void ll_hci_private_free_dma_rx(const uint8_t *p) { (void)p; frees++; }
int le_hci_send_acl_packet(const uint8_t *p, uint16_t n)
{
	uint8_t back[7] = { 0x13, 5, 1, p[0], p[1] & 0x0F, 1, 0 };   /* Number Of Completed Packets: at once */
	sent++;
	if (n >= 11 && n - 11 <= 20 && p[6] == 4 && p[8] == 0x1B) {   /* ATT Handle Value Notification */
		note_n = n - 11;
		memcpy(note, p + 11, (size_t)note_n);
		crlf += note_n == 2 && note[0] == '\r' && note[1] == '\n';
	}
	if (full)
		return 0;
	if (n >= 20 && p[6] == 5 && p[8] == 0x12) {           /* L2CAP signalling, Connection Parameter Update Request */
		unsigned lo = p[12] | p[13] << 8, hi = p[14] | p[15] << 8;
		if (lo == 12 && hi == 12) req_fast++;
		else if (lo == 24 && hi == 40) req_slow++;
		else bad++;
	}
	hci_packet_handler(4, back, sizeof back);
	return 0;
}

uint8_t __btram_data_start[4], __btram_data_end[4], __btram_data_load[4], __btram_bss_start[4], __btram_bss_end[4], __btram_heap_start[4], __btram_heap_end[4];
int config_btctler_le_roles, config_btctler_le_hw_nums;
char gRadioName[16] = "TEST";
int os_taskq_pend(const char *t, int *m, int n) { (void)t; (void)m; (void)n; return 0; }
void hci_controller_run_loop(void)
{
	uint8_t b[7] = { 0x13, 5, 1, 0x40, 0, CREDITS, 0 };

	now += step;
	if (back_at && (int32_t)(now - back_at) >= 0) {
		back_at = 0;
		hci_packet_handler(4, b, sizeof b);
	}
}
uint8_t CALIB_Byte(uint16_t a) { (void)a; return 0; }
uint32_t FLASH_Read(uint32_t a, uint8_t *b, uint32_t n) { (void)a; memset(b, 0, n); return n; }

/* the library's decryption: the first byte of the key is the sum, the counter (low byte) is in the check, the plain text is the packet */
void __real_ccm_memory_v2(const uint8_t *key, const uint8_t *nonce, const uint8_t *aad, uint32_t aad_len, uint8_t *out, uint32_t len,
                          const uint8_t *in, uint8_t *mic, uint32_t mic_len, uint32_t decrypt)
{
	(void)aad; (void)aad_len; (void)mic_len; (void)decrypt;
	memcpy(out, in, len);
	for (int i = 0; i < 4; i++)
		mic[i] = (uint8_t)(nonce[i] ^ key[0]);
}

static struct { uint32_t count, iv[2]; uint8_t key[16]; } inst;   /* as in the library's link: the counter 12 bytes before the key */

/* a packet the phone sent with counter c, as le_hw_upload_data hands it over: what the radio makes of it, 0 = thrown away */
static int packet(uint32_t c)
{
	uint8_t in[14] = { 10, 11, 12, 13, 14, 15, 16, 17, 18, 19 }, out[10], mic[16], nonce[13] = { 0 };

	for (int i = 0; i < 4; i++) {
		in[10 + i] = (uint8_t)((uint8_t)(c >> 8 * i) ^ inst.key[0]);
		nonce[i] = (uint8_t)(inst.count >> 8 * i);
	}
	inst.count++;                            /* the library counts first */
	__wrap_ccm_memory_v2(inst.key, nonce, nonce, 1, out, 10, in, mic, 4, 1);
	return out[0] == 10 && out[9] == 19 ? 1 : out[0] == 0xFF && out[9] == 0xFF ? 0 : -1;
}

/* the rest of the controller: nothing */
__asm__(".text\n"
	".globl bt_max_pwr_set, bt_pll_para, btctrler_task_init, BTGLUE_QueueReset, BTGLUE_TimersReset, BTGLUE_TimersRun, dev_hci_set_event_mask\n"
	".globl FMGLUE_BtHeap, hci_controller_destory, hci_controller_init, hci_transport_h4_controller_instance, IRQ_Free, IRQ_GlobalOn, IRQ_Init\n"
	".globl le_controller_set_mac, le_controller_set_random_mac, ll_event_handler, ll_hci_adv_enable, ll_hci_adv_scan_response_set_data\n"
	".globl ll_hci_adv_set_data, ll_hci_adv_set_params, ll_hci_cmd_handler, ll_hci_disconnect, ll_hci_long_term_key_request_nagative_reply\n"
	".globl ll_hci_long_term_key_request_reply, ll_hci_scan_enable, ll_hci_scan_set_params, ll_hci_set_event_mask\n"
	"bt_max_pwr_set: bt_pll_para: btctrler_task_init: BTGLUE_QueueReset: BTGLUE_TimersReset: BTGLUE_TimersRun: dev_hci_set_event_mask:\n"
	"FMGLUE_BtHeap: hci_controller_destory: hci_controller_init: hci_transport_h4_controller_instance: IRQ_Free: IRQ_GlobalOn: IRQ_Init:\n"
	"le_controller_set_mac: le_controller_set_random_mac: ll_event_handler: ll_hci_adv_enable: ll_hci_adv_scan_response_set_data:\n"
	"ll_hci_adv_set_data: ll_hci_adv_set_params: ll_hci_cmd_handler: ll_hci_disconnect: ll_hci_long_term_key_request_nagative_reply:\n"
	"ll_hci_long_term_key_request_reply: ll_hci_scan_enable: ll_hci_scan_set_params: ll_hci_set_event_mask: ret\n");

static void check(bool ok, const char *what) { printf("%-5s %s\n", ok ? "ok" : "FAIL", what); bad += !ok; }

static void got_bytes(const uint8_t *d, uint16_t n)
{
	for (int i = 0; i < n; i++)
		last[(got + i) & 255u] = d[i];
	got += n;
}

static uint16_t rx_handle;
static void phone(uint16_t cid, const uint8_t *att, int n)   /* one packet from the phone */
{
	uint8_t p[64] = { 0x40, 0x20, (uint8_t)(n + 4), 0, (uint8_t)n, 0, (uint8_t)cid, (uint8_t)(cid >> 8) };
	memcpy(p + 8, att, (size_t)n);
	hci_packet_handler(2, p, (uint16_t)(8 + n));
}

static void write20(uint8_t tag)
{
	uint8_t a[23] = { 0x52, (uint8_t)rx_handle, (uint8_t)(rx_handle >> 8) };
	memset(a + 3, tag, 20);
	phone(4, a, 23);
}

static void run(uint32_t ms) { for (uint32_t i = 0; i < ms; i += 10) { now += 10; BTLE_Tick(); } }

static void interval(unsigned v)
{
	uint8_t e[12] = { 0x3E, 10, 0x03, 0, 0x40, 0, (uint8_t)v, (uint8_t)(v >> 8), 0, 0, 0x90, 1 };
	hci_packet_handler(4, e, 12);
}

int main(void)
{
	uint8_t e[21] = { 0x3E, 19, 0x01, 0, 0x40, 0, 1, 0, 1, 2, 3, 4, 5, 6, 24, 0, 0, 0, 0x90, 1, 0 };

	s_on = s_ser = 1;
	now = 1000000;
	s_rx = got_bytes;
	s_kind = 1;
	hci_packet_handler(4, e, sizeof e);
	run(100);
	check(s_conn && req_slow == 1 && !req_fast, "a new link: slow asked");
	for (unsigned h = 1; h < 40 && !got; h++) {           /* the RX characteristic's value: the handle that takes a write */
		rx_handle = (uint16_t)h;
		write20(0);
		run(10);
	}
	check(got == 20, "a write gets to the radio");
	run(10000);
	req_fast = req_slow = 0;
	check(!s_fast, "quiet: slow");

	got = 0;
	frees = 0;
	for (int i = 0; i < 24; i++)                          /* three lines of an update, between two ticks */
		write20((uint8_t)(i + 1));
	run(10);
	check(got == 480 && frees == 24 && !gBtLe.acl_dropped, "24 packets at once: none lost, every buffer given back");
	check(last[0] == 13 && last[223] == 24 && last[255] == 13, "in order");
	run(600);
	check(s_fast && req_fast == 1 && !req_slow, "much comes in: fast asked, once");
	interval(12);
	run(1000);
	check(req_fast == 1 && !req_slow, "fast given: nothing more asked");
	interval(6);
	run(1000);
	check(!req_slow, "faster than that: left");
	run(6000);
	check(!s_fast && req_slow == 1, "quiet for 5 s: slow asked");
	interval(6);
	run(100);
	check(req_slow == 2, "a phone that stays fast when it is quiet: asked again");
	for (int i = 0; i < 10; i++)
		interval(6), run(100);
	check(req_slow == 3, "three times at most");
	for (int k = 0; k < 4; k++) {                         /* a command now and then */
		write20(9);
		run(2000);
	}
	check(!s_fast && req_fast == 1, "a command now and then: stays slow");
	req_fast = req_slow = 0;                              /* the sound is on (Listen), and the channel quiet */
	BT_KeepFast(true);
	run(600);
	check(s_fast && req_fast == 1, "the sound on: fast asked before any of it");
	interval(12);
	run(60000);
	check(s_fast && req_fast == 1 && !req_slow, "  and a quiet minute later still fast");
	BT_KeepFast(false);
	run(4000);
	check(s_fast && !req_slow, "the sound off: fast for a while");
	run(2000);
	check(!s_fast && req_slow == 1, "  then slow");
	interval(24);
	{                                                     /* notifications on, then a controller that gives no credits back */
		uint8_t a[5] = { 0x12, (uint8_t)GATT_H_TX_CCCD, (uint8_t)(GATT_H_TX_CCCD >> 8), 1, 0 };
		const uint8_t line[20] = "~0xAAAAAAAAAAAAAAAAA";
		int k = 0;
		phone(4, a, 5);
		run(10);
		full = true;
		sent = 0;
		for (int i = 0; i < 6; i++)
			k += BT_SendStart(line, 20) == 20;
		check(GATT_NotifyOn() && k == 6 && sent == 6 && BT_SendStart(line, 20) == 0, "BT_SendStart: 6 notifications on the 6 credits, then none");
		now += 1500;
		check(BT_SendStart(line, 20) == 0 && sent == 6, "  and none after a second without a credit back either");
		now += 1500;
		check(BT_Send(line, 20) == 0 && sent == 7, "  a reply (BT_Send) still goes out then");
		{                                                 /* the link stalls: no credit comes back */
			static const uint8_t reply[60] = "@screen MAIN freq 146.520 RX rssi -130 quiet MR 0 up_ms 1234";
			uint8_t back[7] = { 0x13, 5, 1, 0x40, 0, CREDITS, 0 };   /* Number Of Completed Packets */
			uint32_t t;
			step = 1;
			wd = 0;
			BTLE_Tick();                                  /* a new pass of the main loop */
			t = now;
			check(BT_Send(reply, 60) == -1 && now - t >= SEND_WAIT_MS && now - t < SEND_WAIT_MS + 10 && sent == 7,
			      "a stalled link: BT_Send gives up after SEND_WAIT_MS");
			check(wd >= SEND_WAIT_MS - 10, "  and clears the watchdog as it waits");
			t = now;
			check(BT_Send(reply, 20) == -1 && now - t < 3 && sent == 7, "  the next reply in the same pass does not wait");
			BTLE_Tick();                                  /* the next pass, and the credits come back */
			hci_packet_handler(4, back, sizeof back);
			k = (int)sent;
			check(BT_Send(reply, 60) == 0 && sent >= (unsigned)k + 3, "  a new pass with credits back: it sends again");
			step = 0;
		}
		full = false;
		s_credits = CREDITS;
		k = (int)sent;
		check(BT_SendStart(line, 20) == 20 && sent == (unsigned)k + 1, "credits back: it sends again");
		run(10);
	}
	{                                                     /* a line cut short by BT_Send: the next one starts on its own */
		static const uint8_t pic[40] = "~3xAAAABBBBCCCCDDDDEEEEFFFFGGGGHHHH12\r\n", next[40] = "~4xIIIIJJJJKKKKLLLLMMMMNNNNOOOOPPPP34\r\n";
		static const uint8_t ok[] = "@ok\r\n", pong[] = "@pong\r\n", reply[60] = "@screen MAIN freq 146.520 RX rssi -130 quiet MR 0 up_ms 1234";
		uint8_t back[7] = { 0x13, 5, 1, 0x40, 0, CREDITS, 0 };
		uint32_t t;
		int k;
		full = true;
		step = 1;
		s_credits = 1;
		BTLE_Tick();                                      /* a pass */
		check(BT_SendStart(pic, 39) == 20 && s_open, "a picture line part sent on the last credit");
		t = now;
		check(BT_Send(ok, 5) == -1 && now - t >= SEND_WAIT_MS && s_cut, "  a reply then dropped: the line is cut");
		BTLE_Tick();
		s_credits = 1;
		crlf = 0;
		k = (int)sent;
		check(BT_SendStart(next, 39) == 0 && crlf == 1 && sent == (unsigned)k + 1 && !s_cut && !s_open,
		      "  then a CR LF of its own first, on the one credit");
		hci_packet_handler(4, back, sizeof back);
		check(BT_SendStart(next, 39) == 20 && note_n == 20 && !memcmp(note, next, 20) && crlf == 1, "  then the next line as it is");
		check(BT_SendStart(next + 20, 19) == 19 && !s_open, "  its end: no line part sent");
		s_credits = 0;
		BTLE_Tick();
		check(BT_Send(ok, 5) == -1 && !s_cut, "a reply dropped between lines: nothing cut");
		BTLE_Tick();
		hci_packet_handler(4, back, sizeof back);
		check(BT_Send(pong, 7) == 0 && note_n == 7 && note[0] == '@' && crlf == 1, "  the next one goes as it is");
		s_credits = 0;
		BTLE_Tick();
		back_at = now + 800;
		t = now;
		wd = 0;
		check(BTLE_SendAll(pong, 7) == 0 && now - t >= 800 && now - t < 810 && wd >= 790 && note[0] == '@',
		      "BTLE_SendAll (programming) waits past SEND_WAIT_MS for room");
		s_credits = 0;
		BTLE_Tick();
		t = now;
		check(BTLE_SendAll(reply, 60) == -1 && now - t > 2000 && now - t < 2010 && !s_cut, "  and gives up after 2 s, cutting nothing");
		full = false;
		step = 0;
		back_at = 0;
		s_credits = CREDITS;
		run(10);
	}
	got = 0;
	for (int i = 0; i < 40; i++)
		write20(1);
	run(10);
	check(got == 640 && gBtLe.acl_dropped == 8, "more than there is room for: the rest is dropped and counted");
	inst.key[0] = 0x5A;
	inst.count = 7;
	check(packet(900) == 1 && !gBtMic.ok && !gBtMic.bad, "no right one yet: not ours to judge");
	inst.count = 0;
	for (uint32_t i = 0; i < 300; i++)
		if (packet(i) != 1)
			bad++;
	check(gBtMic.ok == 300 && !bad, "300 in order");
	check(packet(299) == 0 && packet(300) == 1 && gBtMic.twice == 1 && gBtMic.ok == 301, "one that came twice is thrown away, the next is right");
	check(packet(302) == 1 && packet(303) == 1 && gBtMic.lost == 1 && gBtMic.ok == 302, "one that never came: the next is good, and so on");
	check(packet(311) == 1 && packet(312) == 1 && gBtMic.lost == 2, "eight that never came");
	check(packet(310) == 0 && packet(313) == 1 && gBtMic.twice == 2, "an old one again");
	check(packet(5000) == 0 && packet(314 + 1) == 1 && s_mic_row == 0 && gBtMic.bad == 1, "rubbish, then in step again");
	uint32_t cn = 400;
	for (int i = 0; i < 4; i++)
		(void)packet(cn += 1000);
	check(s_mic_row == 4 && gBtMic.bad == 5, "four of them: out of step");
	run(10);
	check(s_mic_row == 0, "the link is ended");
	puts(bad ? "FAILED" : "btrate_host: all passed");
	return bad != 0;
}
