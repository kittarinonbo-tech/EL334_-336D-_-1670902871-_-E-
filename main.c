#include "MK64F12.h"
 
// พิน 74HC595 บน FRDM-K64F
#define SDI_PIN     12  // PTC12 (D8)
#define SFTCLK_PIN  3   // PTC3  (D7)
#define LCHCLK_PIN  23  // PTB23 (D4)
 
// พิน I2C LCD บน FRDM-K64F (Arduino Header D9=PTC4, D6=PTC2)
#define LCD_SDA_PIN 4   // PTC4  (D9)
#define LCD_SCL_PIN 2   // PTC2  (D6)
#define LCD_I2C_ADDR 0x27 // หากจอไม่ขึ้นให้ลองเปลี่ยนเป็น 0x3F
 
// ปุ่มกดบน Multi-function Shield (Active Low: กด=0, ปล่อย=1)
#define BTN_S1_PIN  3   // PTB3  (A1)
#define BTN_S2_PIN  10  // PTB10 (A2)
#define BTN_S3_PIN  11  // PTB11 (A3)
 
// หลอดไฟ LED บน Multi-function Shield (Active Low: 0=ติด, 1=ดับ)
#define LED_D1_PIN  1   // PTD1 (D13)
#define LED_D2_PIN  3   // PTD3 (D12)
#define LED_D3_PIN  2   // PTD2 (D11)
 
// ขา Buzzer บน Multi-function Shield (Active Low: 0=ดัง, High-Z=เงียบ)
#define BUZZER_PIN  1   // PTA1 (D3)
 
// ตั้งค่าเกม
#define CODE_LENGTH     4
#define COUNTDOWN_TIME  60
#define MAX_HEARTS      2
 
// ความถี่โน้ตดนตรี (Hz) สำหรับเพลงผู้ชนะ
#define NOTE_REST 0
#define NOTE_G5   784
#define NOTE_GS5  831   // G#5 / Ab5
#define NOTE_AS5  932   // A#5 / Bb5
#define NOTE_C6   1047
 
typedef struct {
    uint16_t freq;
    uint16_t duration;
} Note_t;
 
// ทำนองเพลงผู้ชนะ (Final Fantasy Victory Fanfare)
const Note_t WIN_MELODY[] = {
    {NOTE_C6,   110},
    {NOTE_REST,  25},
    {NOTE_C6,   110},
    {NOTE_REST,  25},
    {NOTE_C6,   110},
    {NOTE_REST,  25},
    {NOTE_C6,   360},
    {NOTE_GS5,  360},
    {NOTE_AS5,  360},
    {NOTE_C6,   200},
    {NOTE_REST,  40},
    {NOTE_AS5,  130},
    {NOTE_C6,   650}
};
#define WIN_MELODY_LEN (sizeof(WIN_MELODY) / sizeof(WIN_MELODY[0]))
 
// รหัสตัวเลข 0-9 สำหรับ 7-Segment
const uint8_t SEGMENT_MAP[10] = {
    0xC0, 0xF9, 0xA4, 0xB0, 0x99, 0x92, 0x82, 0xF8, 0x80, 0x90
};
 
#define CHAR_BLANK  0xFF
#define CHAR_DASH   0xBF
#define CHAR_P      0x8C
#define CHAR_A      0x88
#define CHAR_S      0x92
#define CHAR_F      0x8E
#define CHAR_I      0xF9
#define CHAR_L      0xC7
 
const uint8_t DIGIT_SELECT[4] = { 0x01, 0x02, 0x04, 0x08 };
 
typedef enum {
    STATE_SELECT_PLAYER = 0, // เลือกผู้เล่นที่จะเป็นฝ่ายทาย (P1 หรือ P2)
    STATE_SET_CODE,          // อีกฝ่ายตั้งรหัสลับ 4 หลัก
    STATE_GUESS_CODE,        // ฝ่ายที่เลือกทายรหัส 4 หลัก + นับถอยหลัง 60 วิ
    STATE_RESULT_PASS,       // ทายถูกต้อง (PASS)
    STATE_RESULT_FAIL,       // หมดเวลา (FAIL)
    STATE_GAME_OVER          // หัวใจฝั่งใดฝั่งหนึ่งหมด (จบเกม)
} GameState_t;
 
volatile uint32_t msTicks = 0;
 
void SysTick_Handler(void) {
    msTicks++;
}
 
void Buzzer_On(void) {
    PTA->PCOR = (1U << BUZZER_PIN);
    PTA->PDDR |= (1U << BUZZER_PIN);
}
 
void Buzzer_Off(void) {
    PTA->PDDR &= ~(1U << BUZZER_PIN);
}
 
void Delay_us(uint32_t us) {
    uint32_t loops = (SystemCoreClock / 1000000U) * us / 4U;
    while (loops--) {
        __NOP();
    }
}
 
void Delay_ms(uint32_t ms) {
    uint32_t start = msTicks;
    while ((msTicks - start) < ms);
}
 
// ==========================================
// ส่วนควบคุม I2C LCD (Software I2C: D9=SDA, D6=SCL)
// ==========================================
#define SDA_HIGH() (PTC->PSOR = (1U << LCD_SDA_PIN))
#define SDA_LOW()  (PTC->PCOR = (1U << LCD_SDA_PIN))
#define SCL_HIGH() (PTC->PSOR = (1U << LCD_SCL_PIN))
#define SCL_LOW()  (PTC->PCOR = (1U << LCD_SCL_PIN))
 
void I2C_Start(void) {
    SDA_HIGH(); SCL_HIGH(); Delay_us(5);
    SDA_LOW();  Delay_us(5);
    SCL_LOW();  Delay_us(5);
}
 
void I2C_Stop(void) {
    SDA_LOW();  SCL_HIGH(); Delay_us(5);
    SDA_HIGH(); Delay_us(5);
}
 
void I2C_WriteByte(uint8_t data) {
    for (uint8_t i = 0; i < 8; i++) {
        if (data & 0x80) SDA_HIGH();
        else             SDA_LOW();
        Delay_us(3);
        SCL_HIGH(); Delay_us(5);
        SCL_LOW();  Delay_us(3);
        data <<= 1;
    }
    // ข้ามจังหวะ ACK (ปล่อย SDA เป็น Input ชั่วคราว)
    PTC->PDDR &= ~(1U << LCD_SDA_PIN);
    Delay_us(3);
    SCL_HIGH(); Delay_us(5);
    SCL_LOW();  Delay_us(3);
    PTC->PDDR |= (1U << LCD_SDA_PIN);
}
 
void LCD_SendNibble(uint8_t nibble, uint8_t rs) {
    uint8_t data = (nibble & 0xF0) | (rs ? 0x01 : 0x00) | 0x08; // 0x08 = เปิดไฟ Backlight
    I2C_Start();
    I2C_WriteByte(LCD_I2C_ADDR << 1);
    I2C_WriteByte(data | 0x04); // Enable = 1
    Delay_us(2);
    I2C_WriteByte(data & ~0x04); // Enable = 0
    I2C_Stop();
    Delay_us(50);
}
 
void LCD_SendByte(uint8_t val, uint8_t rs) {
    LCD_SendNibble(val & 0xF0, rs);
    LCD_SendNibble((val << 4) & 0xF0, rs);
}
 
void LCD_Cmd(uint8_t cmd) {
    LCD_SendByte(cmd, 0);
    if (cmd == 0x01 || cmd == 0x02) Delay_ms(2);
}
 
void LCD_Data(uint8_t data) {
    LCD_SendByte(data, 1);
}
 
void LCD_SetCursor(uint8_t col, uint8_t row) {
    uint8_t row_offsets[] = {0x00, 0x40};
    LCD_Cmd(0x80 | (col + row_offsets[row]));
}
 
void LCD_Print(const char *str) {
    while (*str) {
        LCD_Data((uint8_t)*str++);
    }
}
 
void LCD_CreateHeartChar(void) {
    // สร้างไอคอนรูปหัวใจ (Custom Char ช่องที่ 0)
    uint8_t heart[8] = {
        0x00, 0x0A, 0x1F, 0x1F, 0x1F, 0x0E, 0x04, 0x00
    };
    LCD_Cmd(0x40); // CGRAM Address 0
    for (uint8_t i = 0; i < 8; i++) {
        LCD_Data(heart[i]);
    }
    LCD_Cmd(0x80);
}
 
void LCD_Init(void) {
    Delay_ms(50);
    LCD_SendNibble(0x30, 0); Delay_ms(5);
    LCD_SendNibble(0x30, 0); Delay_us(150);
    LCD_SendNibble(0x30, 0); Delay_us(150);
    LCD_SendNibble(0x20, 0); Delay_us(150); // โหมด 4-bit
 
    LCD_Cmd(0x28); // 2 บรรทัด, ฟอนต์ 5x8
    LCD_Cmd(0x0C); // เปิดหน้าจอ, ปิดเคอร์เซอร์
    LCD_Cmd(0x06); // เลื่อนเคอร์เซอร์อัตโนมัติ
    LCD_Cmd(0x01); // ล้างหน้าจอ
    LCD_CreateHeartChar();
}
 
// ฟังก์ชันอัปเดตหน้าจอ LCD แสดง P1 และ P2 อยู่คนละฝั่งพร้อมรูปหัวใจฝั่งละ 2 ดวง
void LCD_UpdateStatus(uint8_t p1_hearts, uint8_t p2_hearts, GameState_t state, uint8_t active_guesser) {
    // บรรทัดที่ 1: "P1 ♥♥      P2 ♥♥"
    LCD_SetCursor(0, 0);
    LCD_Print("P1 ");
    LCD_Data(p1_hearts >= 1 ? 0x00 : ' '); // ดวงที่ 1 (0x00 คือรูปหัวใจ)
    LCD_Data(p1_hearts >= 2 ? 0x00 : ' '); // ดวงที่ 2
 
    LCD_Print("      P2 ");
    LCD_Data(p2_hearts >= 1 ? 0x00 : ' '); // ดวงที่ 1
    LCD_Data(p2_hearts >= 2 ? 0x00 : ' '); // ดวงที่ 2
 
    // บรรทัดที่ 2: แสดงสถานะปัจจุบัน
    LCD_SetCursor(0, 1);
    if (p1_hearts == 0) {
        LCD_Print("P2 WIN! S3:RESET");
    } else if (p2_hearts == 0) {
        LCD_Print("P1 WIN! S3:RESET");
    } else {
        switch (state) {
            case STATE_SELECT_PLAYER:
                if (active_guesser == 1) LCD_Print("PICK: P1 GUESS  ");
                else                     LCD_Print("PICK: P2 GUESS  ");
                break;
            case STATE_SET_CODE:
                if (active_guesser == 1) LCD_Print("P2 SET CODE...  ");
                else                     LCD_Print("P1 SET CODE...  ");
                break;
            case STATE_GUESS_CODE:
                if (active_guesser == 1) LCD_Print("P1 GUESSING!    ");
                else                     LCD_Print("P2 GUESSING!    ");
                break;
            case STATE_RESULT_PASS:
                LCD_Print("PASS! S3:NEXT   ");
                break;
            case STATE_RESULT_FAIL:
                LCD_Print("FAIL! S3:NEXT   ");
                break;
            default:
                LCD_Print("                ");
                break;
        }
    }
}
 
// ==========================================
// ส่วนควบคุม 7-Segment และ Buzzer
// ==========================================
void Play_Tone_Slice(uint16_t freq, uint16_t slice_ms) {
    if (freq == 0) {
        Buzzer_Off();
        uint32_t start = msTicks;
        while ((msTicks - start) < slice_ms);
        return;
    }
 
    uint32_t half_period_us = 500000U / freq;
    uint32_t cycles = ((uint32_t)freq * slice_ms) / 1000U;
    if (cycles == 0) cycles = 1;
 
    for (uint32_t i = 0; i < cycles; i++) {
        Buzzer_On();
        Delay_us(half_period_us);
        Buzzer_Off();
        Delay_us(half_period_us);
    }
}
 
void GPIO_Init(void) {
    SIM->SCGC5 |= (SIM_SCGC5_PORTA_MASK | SIM_SCGC5_PORTB_MASK | 
                   SIM_SCGC5_PORTC_MASK | SIM_SCGC5_PORTD_MASK);
 
    // 1. ตั้งค่าขา Buzzer
    PORTA->PCR[BUZZER_PIN] = PORT_PCR_MUX(1);
    Buzzer_Off();
 
    // 2. ตั้งค่า Output สำหรับ 74HC595 และ I2C LCD (Port C & B)
    PORTC->PCR[SDI_PIN]     = PORT_PCR_MUX(1);
    PORTC->PCR[SFTCLK_PIN]  = PORT_PCR_MUX(1);
    PORTC->PCR[LCD_SDA_PIN] = PORT_PCR_MUX(1);
    PORTC->PCR[LCD_SCL_PIN] = PORT_PCR_MUX(1);
    PORTB->PCR[LCHCLK_PIN]  = PORT_PCR_MUX(1);
 
    PTC->PDDR |= (1U << SDI_PIN) | (1U << SFTCLK_PIN) | (1U << LCD_SDA_PIN) | (1U << LCD_SCL_PIN);
    PTB->PDDR |= (1U << LCHCLK_PIN);
 
    PTC->PCOR = (1U << SDI_PIN) | (1U << SFTCLK_PIN);
    PTC->PSOR = (1U << LCD_SDA_PIN) | (1U << LCD_SCL_PIN);
    PTB->PCOR = (1U << LCHCLK_PIN);
 
    // 3. ตั้งค่า Input สำหรับปุ่ม S1, S2, S3 (Port B)
    PORTB->PCR[BTN_S1_PIN] = PORT_PCR_MUX(1);
    PORTB->PCR[BTN_S2_PIN] = PORT_PCR_MUX(1);
    PORTB->PCR[BTN_S3_PIN] = PORT_PCR_MUX(1);
    PTB->PDDR &= ~((1U << BTN_S1_PIN) | (1U << BTN_S2_PIN) | (1U << BTN_S3_PIN));
 
    // 4. ตั้งค่า Output สำหรับ LED D1, D2, D3 (Port D)
    PTD->PSOR = (1U << LED_D1_PIN) | (1U << LED_D2_PIN) | (1U << LED_D3_PIN);
    PORTD->PCR[LED_D1_PIN] = PORT_PCR_MUX(1);
    PORTD->PCR[LED_D2_PIN] = PORT_PCR_MUX(1);
    PORTD->PCR[LED_D3_PIN] = PORT_PCR_MUX(1);
    PTD->PDDR |= (1U << LED_D1_PIN) | (1U << LED_D2_PIN) | (1U << LED_D3_PIN);
}
 
void ShiftOut_Byte(uint8_t data) {
    for (int i = 7; i >= 0; i--) {
        if (data & (1U << i)) PTC->PSOR = (1U << SDI_PIN);
        else                  PTC->PCOR = (1U << SDI_PIN);
        PTC->PSOR = (1U << SFTCLK_PIN);
        __NOP(); __NOP();
        PTC->PCOR = (1U << SFTCLK_PIN);
    }
}
 
void Display_Raw_Digit(uint8_t digit_index, uint8_t seg_code) {
    PTB->PCOR = (1U << LCHCLK_PIN);
    ShiftOut_Byte(seg_code);
    ShiftOut_Byte(DIGIT_SELECT[digit_index]);
    PTB->PSOR = (1U << LCHCLK_PIN);
}
 
void Display_4Chars_With_Audio(uint8_t c0, uint8_t c1, uint8_t c2, uint8_t c3, uint16_t tone_freq) {
    uint8_t chars[4] = {c0, c1, c2, c3};
    for (uint8_t i = 0; i < 4; i++) {
        Display_Raw_Digit(i, chars[i]);
        if (tone_freq > 0) {
            Play_Tone_Slice(tone_freq, 2);
        } else {
            uint32_t cur = msTicks;
            while ((msTicks - cur) < 2);
        }
    }
}
 
int main(void) {
    GPIO_Init();
    SystemCoreClockUpdate();
    SysTick_Config(SystemCoreClock / 1000);
 
    LCD_Init();
 
    GameState_t state = STATE_SELECT_PLAYER;
    uint8_t active_guesser = 1; // 1 = P1 เป็นฝ่ายเล่น(ทาย), 2 = P2 เป็นฝ่ายเล่น(ทาย)
    uint8_t p1_hearts = MAX_HEARTS;
    uint8_t p2_hearts = MAX_HEARTS;
 
    uint8_t secret_code[CODE_LENGTH] = {0};
    uint8_t guess_code[CODE_LENGTH]  = {0};
    uint8_t set_step = 0;
    uint8_t guess_step = 0;
    uint8_t correct_digits = 0;
 
    uint8_t countdown = COUNTDOWN_TIME;
    uint32_t last_second_tick = msTicks;
 
    uint8_t buzzer_active = 0;
    uint32_t buzzer_start_tick = 0;
    uint32_t buzzer_duration = 0;
 
    uint8_t melody_playing = 0;
    uint8_t melody_index = 0;
    uint32_t note_start_tick = 0;
    uint16_t current_tone_freq = 0;
 
    uint8_t prev_s1 = 1, prev_s2 = 1, prev_s3 = 1;
    uint32_t deb_s1 = 0, deb_s2 = 0, deb_s3 = 0;
 
    // อัปเดตจอ LCD ครั้งแรก
    LCD_UpdateStatus(p1_hearts, p2_hearts, state, active_guesser);
 
    while (1) {
        // 1. อ่านสถานะปุ่มกด (0 = กด, 1 = ปล่อย)
        uint8_t curr_s1 = (PTB->PDIR & (1U << BTN_S1_PIN)) ? 1 : 0;
        uint8_t curr_s2 = (PTB->PDIR & (1U << BTN_S2_PIN)) ? 1 : 0;
        uint8_t curr_s3 = (PTB->PDIR & (1U << BTN_S3_PIN)) ? 1 : 0;
 
        uint8_t pressed_btn = 0;
        if (prev_s1 == 1 && curr_s1 == 0 && (msTicks - deb_s1) > 50) {
            deb_s1 = msTicks;
            pressed_btn = 1;
        }
        prev_s1 = curr_s1;
 
        if (prev_s2 == 1 && curr_s2 == 0 && (msTicks - deb_s2) > 50) {
            deb_s2 = msTicks;
            pressed_btn = 2;
        }
        prev_s2 = curr_s2;
 
        if (prev_s3 == 1 && curr_s3 == 0 && (msTicks - deb_s3) > 50) {
            deb_s3 = msTicks;
            pressed_btn = 3;
        }
        prev_s3 = curr_s3;
 
        // 2. ควบคุม LED D1, D2, D3
        if (state == STATE_RESULT_PASS || state == STATE_GAME_OVER) {
            uint8_t blink_phase = (msTicks / 150) % 3;
            PTD->PSOR = (1U << LED_D1_PIN) | (1U << LED_D2_PIN) | (1U << LED_D3_PIN);
            if (blink_phase == 0)      PTD->PCOR = (1U << LED_D1_PIN);
            else if (blink_phase == 1) PTD->PCOR = (1U << LED_D2_PIN);
            else                       PTD->PCOR = (1U << LED_D3_PIN);
        } else if (state == STATE_SELECT_PLAYER) {
            PTD->PSOR = (1U << LED_D1_PIN) | (1U << LED_D2_PIN) | (1U << LED_D3_PIN);
            if (active_guesser == 1) PTD->PCOR = (1U << LED_D1_PIN);
            else                     PTD->PCOR = (1U << LED_D2_PIN);
        } else {
            if (curr_s1 == 0) PTD->PCOR = (1U << LED_D1_PIN);
            else              PTD->PSOR = (1U << LED_D1_PIN);
 
            if (curr_s2 == 0) PTD->PCOR = (1U << LED_D2_PIN);
            else              PTD->PSOR = (1U << LED_D2_PIN);
 
            if (curr_s3 == 0) PTD->PCOR = (1U << LED_D3_PIN);
            else              PTD->PSOR = (1U << LED_D3_PIN);
        }
 
        // 3. ลอจิกการทำงานตามสถานะเกม
        switch (state) {
            case STATE_SELECT_PLAYER:
                Display_4Chars_With_Audio(CHAR_P, CHAR_DASH, SEGMENT_MAP[active_guesser], CHAR_BLANK, 0);
 
                if (pressed_btn == 1) {
                    // กด S1 สลับเลือกว่าใครจะเป็นฝ่ายทาย (P1 หรือ P2)
                    active_guesser = (active_guesser == 1) ? 2 : 1;
                    LCD_UpdateStatus(p1_hearts, p2_hearts, state, active_guesser);
 
                    Buzzer_On();
                    buzzer_active = 1;
                    buzzer_start_tick = msTicks;
                    buzzer_duration = 50;
                } else if (pressed_btn == 3) {
                    // กด S3 ยืนยัน -> อีกฝั่งจะเป็นคนตั้งรหัส
                    Buzzer_On();
                    buzzer_active = 1;
                    buzzer_start_tick = msTicks;
                    buzzer_duration = 150;
 
                    set_step = 0;
                    state = STATE_SET_CODE;
                    LCD_UpdateStatus(p1_hearts, p2_hearts, state, active_guesser);
                }
                break;
 
            case STATE_SET_CODE: {
                // แสดงชื่อคนตั้งรหัสบน 7-Segment (ถ้า P1 ทาย คนตั้งคือ P2)
                uint8_t setter_player = (active_guesser == 1) ? 2 : 1;
                Display_4Chars_With_Audio(CHAR_P, SEGMENT_MAP[setter_player], CHAR_DASH, SEGMENT_MAP[set_step], 0);
 
                if (pressed_btn != 0) {
                    secret_code[set_step] = pressed_btn;
                    set_step++;
 
                    if (set_step >= CODE_LENGTH) {
                        Buzzer_On();
                        buzzer_active = 1;
                        buzzer_start_tick = msTicks;
                        buzzer_duration = 150;
 
                        guess_step = 0;
                        correct_digits = 0;
                        countdown = COUNTDOWN_TIME;
                        last_second_tick = msTicks;
                        state = STATE_GUESS_CODE;
                        LCD_UpdateStatus(p1_hearts, p2_hearts, state, active_guesser);
                    }
                }
                break;
            }
 
            case STATE_GUESS_CODE:
                Display_4Chars_With_Audio(SEGMENT_MAP[correct_digits / 10], SEGMENT_MAP[correct_digits % 10], 
                                          SEGMENT_MAP[countdown / 10], SEGMENT_MAP[countdown % 10], 0);
 
                if (pressed_btn != 0) {
                    guess_code[guess_step] = pressed_btn;
                    guess_step++;
 
                    if (guess_step >= CODE_LENGTH) {
                        uint8_t match_count = 0;
                        for (uint8_t i = 0; i < CODE_LENGTH; i++) {
                            if (guess_code[i] == secret_code[i]) {
                                match_count++;
                            }
                        }
 
                        correct_digits = match_count;
 
                        if (correct_digits == CODE_LENGTH) {
                            // ฝ่ายที่เล่นชนะ! -> หักหัวใจฝั่งตรงข้าม 1 ดวง
                            if (active_guesser == 1 && p2_hearts > 0) p2_hearts--;
                            else if (active_guesser == 2 && p1_hearts > 0) p1_hearts--;
 
                            state = STATE_RESULT_PASS;
                            LCD_UpdateStatus(p1_hearts, p2_hearts, state, active_guesser);
 
                            buzzer_active = 0;
                            melody_playing = 1;
                            melody_index = 0;
                            note_start_tick = msTicks;
                            current_tone_freq = WIN_MELODY[0].freq;
                        } else {
                            // ทายผิด -> ส่งเสียงเตือนสั้นๆ
                            Buzzer_On();
                            buzzer_active = 1;
                            buzzer_start_tick = msTicks;
                            buzzer_duration = 200;
                            guess_step = 0;
                        }
                    }
                }
 
                // นับถอยหลังทุกๆ 1 วินาที
                if (state == STATE_GUESS_CODE && (msTicks - last_second_tick) >= 1000) {
                    last_second_tick += 1000;
                    if (countdown > 0) {
                        countdown--;
                    }
                    if (countdown == 0) {
                        // หมดเวลา (ฝ่ายที่เล่นแพ้) -> หักหัวใจฝ่ายที่เล่น 1 ดวง
                        if (active_guesser == 1 && p1_hearts > 0) p1_hearts--;
                        else if (active_guesser == 2 && p2_hearts > 0) p2_hearts--;
 
                        state = STATE_RESULT_FAIL;
                        LCD_UpdateStatus(p1_hearts, p2_hearts, state, active_guesser);
 
                        Buzzer_On();
                        buzzer_active = 1;
                        buzzer_start_tick = msTicks;
                        buzzer_duration = 3000;
                    }
                }
                break;
 
            case STATE_RESULT_PASS:
                if (melody_playing) {
                    if ((msTicks - note_start_tick) >= WIN_MELODY[melody_index].duration) {
                        melody_index++;
                        if (melody_index >= WIN_MELODY_LEN) {
                            melody_playing = 0;
                            current_tone_freq = 0;
                            Buzzer_Off();
                        } else {
                            note_start_tick = msTicks;
                            current_tone_freq = WIN_MELODY[melody_index].freq;
                        }
                    }
                }
                Display_4Chars_With_Audio(CHAR_P, CHAR_A, CHAR_S, CHAR_S, current_tone_freq);
 
                // กด S3 เพื่อเล่นรอบถัดไป (หรือรีเซ็ตเกมหากหัวใจหมด)
                if (pressed_btn == 3) {
                    melody_playing = 0;
                    current_tone_freq = 0;
                    Buzzer_Off();
 
                    if (p1_hearts == 0 || p2_hearts == 0) {
                        p1_hearts = MAX_HEARTS;
                        p2_hearts = MAX_HEARTS;
                    }
                    state = STATE_SELECT_PLAYER;
                    LCD_UpdateStatus(p1_hearts, p2_hearts, state, active_guesser);
                }
                break;
 
            case STATE_RESULT_FAIL:
                Display_4Chars_With_Audio(CHAR_F, CHAR_A, CHAR_I, CHAR_L, 0);
 
                // กด S3 เพื่อเล่นรอบถัดไป (หรือรีเซ็ตเกมหากหัวใจหมด)
                if (pressed_btn == 3) {
                    buzzer_active = 0;
                    Buzzer_Off();
 
                    if (p1_hearts == 0 || p2_hearts == 0) {
                        p1_hearts = MAX_HEARTS;
                        p2_hearts = MAX_HEARTS;
                    }
                    state = STATE_SELECT_PLAYER;
                    LCD_UpdateStatus(p1_hearts, p2_hearts, state, active_guesser);
                }
                break;
 
            default:
                break;
        }
 
        // 4. ปิด Buzzer เมื่อครบเวลาที่กำหนด
        if (buzzer_active && (msTicks - buzzer_start_tick) >= buzzer_duration) {
            buzzer_active = 0;
            Buzzer_Off();
        }
    }
}
