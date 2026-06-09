import network
import socket
import time
from machine import Pin, SPI, PWM
import framebuf

# -------------------------------------------------------
# NETWORK configuration
WIFI_SSID = ""
WIFI_PASSWORD = ""
SERVER_IP = ""
SERVER_PORT = 5000
# -------------------------------------------------------

# -------------------------------------------------------
 
# --- LCD pin definitions --------------------------------
BL   = 13
DC   = 8
RST  = 12
MOSI = 11
SCK  = 10
CS   = 9
 
# --- Colour constants (BGR order for ST7789) ------------
WHITE  = 0xFFFF
BLACK  = 0x0000
RED    = 0x07E0
GREEN  = 0xF800
BLUE   = 0x001F
YELLOW = 0x07FF
GREY   = 0x8410

# --------------------------------------------------------
class LCD_1inch3(framebuf.FrameBuffer):
    def __init__(self):
        self.width  = 240
        self.height = 240
        self.cs  = Pin(CS,  Pin.OUT)
        self.rst = Pin(RST, Pin.OUT)
        self.cs(1)
        self.spi = SPI(1, 100000_000, polarity=0, phase=0,
                       sck=Pin(SCK), mosi=Pin(MOSI), miso=None)
        self.dc = Pin(DC, Pin.OUT)
        self.dc(1)
        self.buffer = bytearray(self.height * self.width * 2)
        super().__init__(self.buffer, self.width, self.height, framebuf.RGB565)
        self.init_display()
 
    def write_cmd(self, cmd):
        self.cs(1); self.dc(0); self.cs(0)
        self.spi.write(bytearray([cmd]))
        self.cs(1)
 
    def write_data(self, buf):
        self.cs(1); self.dc(1); self.cs(0)
        self.spi.write(bytearray([buf]))
        self.cs(1)
 
    def init_display(self):
        self.rst(1); self.rst(0); self.rst(1)
        self.write_cmd(0x36); self.write_data(0x70)
        self.write_cmd(0x3A); self.write_data(0x05)
        self.write_cmd(0xB2)
        for b in [0x0C,0x0C,0x00,0x33,0x33]: self.write_data(b)
        self.write_cmd(0xB7); self.write_data(0x35)
        self.write_cmd(0xBB); self.write_data(0x19)
        self.write_cmd(0xC0); self.write_data(0x2C)
        self.write_cmd(0xC2); self.write_data(0x01)
        self.write_cmd(0xC3); self.write_data(0x12)
        self.write_cmd(0xC4); self.write_data(0x20)
        self.write_cmd(0xC6); self.write_data(0x0F)
        self.write_cmd(0xD0); self.write_data(0xA4); self.write_data(0xA1)
        self.write_cmd(0xE0)
        for b in [0xD0,0x04,0x0D,0x11,0x13,0x2B,0x3F,0x54,0x4C,0x18,0x0D,0x0B,0x1F,0x23]:
            self.write_data(b)
        self.write_cmd(0xE1)
        for b in [0xD0,0x04,0x0C,0x11,0x13,0x2C,0x3F,0x44,0x51,0x2F,0x1F,0x1F,0x20,0x23]:
            self.write_data(b)
        self.write_cmd(0x21)
        self.write_cmd(0x11)
        self.write_cmd(0x29)
 
    def show(self):
        self.write_cmd(0x2A)
        for b in [0x00,0x00,0x00,0xEF]: self.write_data(b)
        self.write_cmd(0x2B)
        for b in [0x00,0x00,0x00,0xEF]: self.write_data(b)
        self.write_cmd(0x2C)
        self.cs(1); self.dc(1); self.cs(0)
        self.spi.write(self.buffer)
        self.cs(1)
    
# --- WiFi -----------------------------------------------
def connect_wifi(lcd):
    lcd.fill(BLACK)
    lcd.text("Connecting to", 20, 100, WHITE)
    lcd.text("WiFi...", 20, 115, WHITE)
    lcd.show()
 
    wlan = network.WLAN(network.STA_IF)
    wlan.active(True)
    wlan.connect(WIFI_SSID, WIFI_PASSWORD)
     
    start   = time.time()
    attempt = 0
    while True:
        elapsed = time.time() - start
        interval = 1 if elapsed < 30 else 30
        attempt += 1
         
        if wlan.isconnected():
             ip = wlan.ifconfig()[0]
             lcd.fill(BLACK)
             lcd.text("WiFi connected!", 10, 100, GREEN)
             lcd.text(ip, 10, 115, GREY)
             lcd.show()
             time.sleep(1.5)
             return wlan
        else:
            lcd.fill(BLACK)
            lcd.text("Connecting to", 20, 90, WHITE)
            lcd.text("Wifi...", 20, 105, WHITE)
            lcd.text(f"Attempt {attempt}", 20, 125, GREY)
            if elapsed >= 30:
                lcd.text("Retrying every 30s", 4, 145, GREY)
            lcd.show()


 
# --- Server connection with retry logic -----------------
def connect_server(lcd):
    """
    Tries to connect to the server.
    - First 30 seconds: retry every 1 second
    - After 30 seconds: retry every 30 seconds
    Shows status on LCD. Returns socket or None if interrupted.
    """
    attempt = 0
    start   = time.time()
 
    while True:
        elapsed = time.time() - start
        interval = 1 if elapsed < 30 else 30
        attempt += 1
 
        lcd.fill(BLACK)
        lcd.text("Connecting to", 20, 90, WHITE)
        lcd.text("server...", 20, 105, WHITE)
        lcd.text(f"Attempt {attempt}", 20, 125, GREY)
        if elapsed >= 30:
            lcd.text("Retrying every 30s", 4, 145, GREY)
        lcd.show()
 
        try:
            sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            sock.settimeout(5)
            sock.connect((SERVER_IP, SERVER_PORT))
            sock.settimeout(60)
 
            lcd.fill(BLACK)
            lcd.text("Connected!", 60, 110, GREEN)
            lcd.show()
            time.sleep(1)
            return sock
 
        except Exception as e:
            try:
                sock.close()
            except:
                pass
            lcd.fill(BLACK)
            lcd.text("Server not found", 8, 100, RED)
            lcd.text(str(e)[:28], 4, 115, GREY)
            lcd.text(f"Retry in {interval}s", 20, 135, GREY)
            lcd.show()
            time.sleep(interval)
 
# --- Canvas renderer ------------------------------------
def draw_question_scrolled(lcd, question, options, scroll_y, q_number, score, total):
    """Draw question and options directly onto LCD with scroll offset."""
    lcd.fill(BLACK)

    # Virtual y position (starts negative if scrolled down)
    #y = 6 - scroll_y
    y = 20
    # Question text, word-wrapped
    words = question.split(' ')
    line = ''
    for word in words:
        test = (line + ' ' + word).strip()
        if len(test) > 28:
            if -12 < y < 240:
                lcd.text(line, 4, y, WHITE)
            y += 12
            line = word
        else:
            line = test
    if line:
        if -12 < y < 240:
            lcd.text(line, 4, y, WHITE)
        y += 12

    y += 6
    if 0 < y < 240:
        lcd.hline(0, y, 240, GREY)
    y += 8

    # Answer options
    labels = ["A", "B", "C", "D"]
    colors = [RED, GREEN, BLUE, YELLOW]

    for label, option, color in zip(labels, options, colors):
        oy = y
        if -12 < y < 240:
            lcd.fill_rect(2, y, 16, 12, color)
            lcd.text(label, 4, y + 1, BLACK)
        words2 = option.split(' ')
        line2 = ''
        for word in words2:
            test = (line2 + ' ' + word).strip()
            if len(test) > 24:
                if -12 < oy < 240:
                    lcd.text(line2, 22, oy, WHITE)
                oy += 12
                line2 = word
            else:
                line2 = test
        if line2:
            if -12 < oy < 240:
                lcd.text(line2, 22, oy, WHITE)
            oy += 12
        y = max(oy, y + 14) + 6

    # Record total content height for scroll limits
    total_height = y + scroll_y

    # Header on top (always visible)
    lcd.fill_rect(0, 0, 240, 18, BLUE)
    lcd.text(f"Q{q_number}", 4, 4, WHITE)
    score_str = f"{score}/{total}"
    lcd.text(score_str, 240 - len(score_str) * 8 - 4, 4, YELLOW)

    lcd.show()
    return total_height
 
# --- Feedback screen ------------------------------------
def draw_feedback(lcd, correct, correct_answer, score, total):
    lcd.fill(BLACK)
    if correct:
        lcd.fill_rect(20, 80, 200, 40, GREEN)
        lcd.text("CORRECT!", 60, 94, BLACK)
    else:
        lcd.fill_rect(20, 60, 200, 20, RED)
        lcd.text("WRONG!", 76, 64, WHITE)
        lcd.text("Answer was:", 20, 90, GREY)
        # wrap correct answer
        words = correct_answer.split(' ')
        line  = ''
        y     = 105
        for word in words:
            test = (line + ' ' + word).strip()
            if len(test) > 26:
                lcd.text(line, 20, y, WHITE)
                y += 12
                line = word
            else:
                line = test
        if line:
            lcd.text(line, 20, y, WHITE)
 
    lcd.text(f"Score: {score}/{total}", 20, 190, YELLOW)
    lcd.text("Next in 2s...", 20, 210, GREY)
    lcd.show()
 
# --- Game over screen -----------------------------------
def draw_gameover(lcd, score, total):
    lcd.fill(BLACK)
    lcd.fill_rect(0, 60, 240, 30, BLUE)
    lcd.text("GAME OVER", 52, 68, WHITE)
    pct = (score * 100 // total) if total > 0 else 0
    lcd.text(f"Score: {score}/{total}", 60, 110, YELLOW)
    lcd.text(f"{pct}% correct",         64, 130, WHITE)
    if pct >= 80:
        lcd.text("Excellent!", 68, 160, GREEN)
    elif pct >= 50:
        lcd.text("Not bad!",   72, 160, YELLOW)
    else:
        lcd.text("Keep trying!", 56, 160, RED)
        

    lcd.fill_rect(120, 175, 16, 16, RED)
    lcd.fill_rect(120, 195, 16, 16, GREEN)    
    
    lcd.text("A",124, 179, WHITE)
    lcd.text("B",124, 199, WHITE)    
    
    lcd.text("Play again", 136,179,WHITE)
    lcd.text("Exit", 136,199,WHITE)
    lcd.show()
 
# --- Disconnected screen --------------------------------
def draw_disconnected(lcd):
    lcd.fill(BLACK)
    lcd.fill_rect(0, 0, 240, 18, RED)
    lcd.text("DISCONNECTED", 28, 4, WHITE)
    lcd.text("Reconnecting...", 20, 110, GREY)
    lcd.show()
 
def draw_goodbye(lcd):
    lcd.fill(BLACK)
    lcd.text("Thanks for playing!", 28,4, WHITE)
    lcd.show()
    
def draw_restart(lcd):
    lcd.fill(BLACK)
    lcd.text("Restarting game....", 60,100, WHITE)
    lcd.show()

# --- Helper: wait for all buttons released --------------
def wait_buttons_released(keyA, keyB, keyX, keyY):
    """Wait until no buttons are pressed. Prevents bleed-through."""
    while (keyA.value() == 0 or keyB.value() == 0 or
           keyX.value() == 0 or keyY.value() == 0):
        time.sleep(0.05)
    time.sleep(0.1)  # extra debounce
 
# --- Helper: receive one line from socket ---------------
def recv_line(sock, buf):
    """Receive bytes until newline. Returns (message_string, remaining_buf)."""
    while b"\n" not in buf:
        chunk = sock.recv(256)
        if not chunk:
            raise OSError("Server disconnected")
        buf += chunk
    line, buf = buf.split(b"\n", 1)
    return line.decode('utf-8').strip(), buf

# --- Game loop ------------------------------------------
def run_game(lcd, sock):
    """
    Runs the quiz over the given socket.
    Returns True if game ended normally, False if connection dropped.
    """
    keyA = Pin(15, Pin.IN, Pin.PULL_UP)
    keyB = Pin(17, Pin.IN, Pin.PULL_UP)
    keyX = Pin(19, Pin.IN, Pin.PULL_UP)
    keyY = Pin(21, Pin.IN, Pin.PULL_UP)
    up   = Pin(2,  Pin.IN, Pin.PULL_UP)
    down = Pin(18, Pin.IN, Pin.PULL_UP)
 
    SCROLL_STEP = 12
    VIEW_H      = 222
    buf         = b""
    score       = 0
    total       = 0
 
    try:
        while True:
            # Receive message
            message, buf = recv_line(sock, buf)
 
            # --- GAMEOVER ---
            if message.startswith("GAMEOVER"):
                parts = message.split("|")
                draw_gameover(lcd, int(parts[1]), int(parts[2]))
                
                wait_buttons_released(keyA,keyB,keyX,keyY)
                
                replay = None
                while replay is None:
                    if keyA.value() == 0:
                        replay = 0
                    elif keyB.value() == 0 :
                        replay = 1
                    time.sleep(0.05)
                time.sleep(0.2)                
                sock.sendall(f"{replay}\n".encode('utf-8'))
                if replay == 1:
                    draw_goodbye(lcd)
                    return True
                
                message,buf = recv_line(sock,buf)
                if message.startswith("RESTART"):
                    draw_restart(lcd)
                    score = 0
                    total = 0
                    time.sleep(1)
                    
            # --- TIMEOUT ---
            elif message.startswith("TIMEOUT"):
                lcd.fill(BLACK)
                lcd.text("Timed out!", 60, 110, RED)
                lcd.show()
                time.sleep(1.5)
                
            # --- QUESTION ---
            else:
                parts      = message.split("|")
                question   = parts[0]
                options    = parts[1:5]
                correct_ix = int(parts[5])
                q_number   = int(parts[6])
 
                scroll_y = 0
                VIEW_H = 222
                content_height = draw_question_scrolled(
                    lcd, question, options, scroll_y, q_number, score, total)
                max_scroll = max(0, content_height - VIEW_H)
                wait_buttons_released(keyA, keyB, keyX, keyY)
                # Wait for input
                answer = None
                while answer is None:
                    if   keyA.value() == 0: answer = 0
                    elif keyB.value() == 0: answer = 1
                    elif keyX.value() == 0: answer = 2
                    elif keyY.value() == 0: answer = 3
                    elif up.value() == 0:
                        scroll_y = max(0, scroll_y - 12)
                        content_height = draw_question_scrolled(
                            lcd, question, options, scroll_y, q_number, score, total)
                        time.sleep(0.15)
                    elif down.value() == 0:
                        scroll_y = min(max_scroll, scroll_y + 12)
                        content_height = draw_question_scrolled(
                            lcd, question, options, scroll_y, q_number, score, total)
                        time.sleep(0.15)
                    time.sleep(0.05)
 
                time.sleep(0.2)  # debounce
                sock.sendall(f"{answer}\n".encode('utf-8'))
 
                result, buf = recv_line(sock, buf)
 
                if result.startswith("CORRECT"):
                    p     = result.split("|")
                    score = int(p[1])
                    total = int(p[2])
                    draw_feedback(lcd, True, "", score, total)
                elif result.startswith("WRONG"):
                    p            = result.split("|")
                    correct_text = p[1]
                    score        = int(p[2])
                    total        = int(p[3])
                    draw_feedback(lcd, False, correct_text, score, total)
 
                time.sleep(2)
 
    except OSError as e:
        draw_disconnected(lcd)
        return False  # signal that reconnection is needed


 
# --- Main -----------------------------------------------
def main():
    pwm = PWM(Pin(BL))
    pwm.freq(1000)
    pwm.duty_u16(32768)
    lcd = LCD_1inch3()
    
    # Connect to WiFi once — if it fails, halt
    wlan = connect_wifi(lcd)
    if wlan is None:
        return
 
    # Outer loop: reconnect to server whenever connection drops
    while True:
        sock = connect_server(lcd)  # retries indefinitely with backoff
        if sock is None:
            continue
 
        game_over = run_game(lcd, sock)
 
        try:
            sock.close()
        except:
            pass
 
        if game_over:
            break  # game finished normally, stop
 
        # Connection dropped — loop back and reconnect
        # Score is reset because the server also tracks state
        # and will resume at the correct question
 
main()