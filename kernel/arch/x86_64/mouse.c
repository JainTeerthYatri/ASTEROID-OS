#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <asteroid/mouse.h>
#define PS2_DATA 0x60U
#define PS2_STATUS 0x64U
#define PS2_COMMAND 0x64U
#define PIC1_COMMAND 0x20U
#define PIC1_DATA 0x21U
#define PIC2_COMMAND 0xA0U
#define PIC2_DATA 0xA1U
#define PS2_OUTPUT_FULL 0x01U
#define PS2_INPUT_FULL 0x02U
#define PS2_AUX_DATA 0x20U
#define PS2_ACK 0xFAU
static asteroid_mouse_decoder_t decoder;
static uint32_t screen_width, screen_height;
static volatile asteroid_pointer_event_t event_queue[ASTEROID_MOUSE_BUFFER_CAPACITY];
static volatile uint32_t read_index, write_index, dropped_events;
static inline void outb(uint16_t port,uint8_t value){__asm__ volatile("outb %0,%1"::"a"(value),"Nd"(port));}
static inline uint8_t inb(uint16_t port){uint8_t value;__asm__ volatile("inb %1,%0":"=a"(value):"Nd"(port));return value;}
static bool wait_input_clear(void){for(uint32_t i=0;i<100000U;i++){if((inb(PS2_STATUS)&PS2_INPUT_FULL)==0U)return true;__asm__ volatile("pause");}return false;}
static bool wait_output_full(void){for(uint32_t i=0;i<100000U;i++){if((inb(PS2_STATUS)&PS2_OUTPUT_FULL)!=0U)return true;__asm__ volatile("pause");}return false;}
static bool controller_command(uint8_t value){if(!wait_input_clear())return false;outb(PS2_COMMAND,value);return true;}
static bool controller_data(uint8_t value){if(!wait_input_clear())return false;outb(PS2_DATA,value);return true;}
static bool mouse_write(uint8_t value){if(!controller_command(0xD4U)||!controller_data(value)||!wait_output_full())return false;return inb(PS2_DATA)==PS2_ACK;}
bool asteroid_mouse_decode_byte(asteroid_mouse_decoder_t *state,uint8_t byte,uint32_t width,uint32_t height,asteroid_pointer_event_t *event){
 if(state==NULL||event==NULL||width==0U||height==0U||width>INT32_MAX||height>INT32_MAX)return false;
 /* Reject corrupted decoder state before indexing the fixed three-byte packet. */
 if(state->packet_index>=sizeof(state->packet))state->packet_index=0U;
 if(state->packet_index==0U&&(byte&0x08U)==0U)return false;
 state->packet[state->packet_index++]=byte;
 if(state->packet_index<3U)return false;
 state->packet_index=0U;
 uint8_t flags=state->packet[0];
 if((flags&0xC0U)!=0U)return false;
 int32_t dx=state->packet[1],dy=state->packet[2];
 if((flags&0x10U)!=0U)dx-=256;
 if((flags&0x20U)!=0U)dy-=256;
 int64_t x=(int64_t)state->x+dx,y=(int64_t)state->y-dy;
 if(x<0)x=0;
 if(y<0)y=0;
 if(x>=(int64_t)width)x=(int64_t)width-1;
 if(y>=(int64_t)height)y=(int64_t)height-1;
 state->x=(int32_t)x;state->y=(int32_t)y;state->buttons=(uint8_t)(flags&7U);
 event->x=state->x;event->y=state->y;event->delta_x=dx;event->delta_y=-dy;event->buttons=state->buttons;
 return true;
}
static void enqueue_event(const asteroid_pointer_event_t *event){
 uint32_t next=(write_index+1U)&(ASTEROID_MOUSE_BUFFER_CAPACITY-1U);
 if(next==read_index){++dropped_events;return;}
 event_queue[write_index]=*event;write_index=next;
}
bool asteroid_mouse_init(uint32_t width,uint32_t height){
 if(width==0U||height==0U||width>INT32_MAX||height>INT32_MAX)return false;
 screen_width=width;screen_height=height;
 decoder=(asteroid_mouse_decoder_t){.x=(int32_t)(width/2U),.y=(int32_t)(height/2U)};
 read_index=write_index=dropped_events=0U;
 if(!controller_command(0xA8U)||!controller_command(0x20U)||!wait_output_full())return false;
 uint8_t config=inb(PS2_DATA);config|=0x02U;config&=(uint8_t)~0x20U;
 if(!controller_command(0x60U)||!controller_data(config)||!mouse_write(0xF6U)||!mouse_write(0xF4U))return false;
 uint8_t slave_mask=inb(PIC2_DATA),master_mask=inb(PIC1_DATA);
 outb(PIC2_DATA,(uint8_t)(slave_mask&~0x10U));
 outb(PIC1_DATA,(uint8_t)(master_mask&~0x04U));
 return true;
}
void asteroid_mouse_interrupt(void){
 uint8_t status=inb(PS2_STATUS);
 if((status&PS2_OUTPUT_FULL)!=0U&&(status&PS2_AUX_DATA)!=0U){
  asteroid_pointer_event_t event;uint8_t byte=inb(PS2_DATA);
  if(asteroid_mouse_decode_byte(&decoder,byte,screen_width,screen_height,&event))enqueue_event(&event);
 }
 outb(PIC2_COMMAND,0x20U);outb(PIC1_COMMAND,0x20U);
}
bool asteroid_mouse_read_event(asteroid_pointer_event_t *event){
 if(event==NULL||read_index==write_index)return false;
 *event=event_queue[read_index];read_index=(read_index+1U)&(ASTEROID_MOUSE_BUFFER_CAPACITY-1U);return true;
}
uint32_t asteroid_mouse_dispatch_pending(asteroid_compositor_t *compositor){
 if(compositor==NULL)return 0U;
 uint32_t delivered=0U;asteroid_pointer_event_t event;
 while(asteroid_mouse_read_event(&event))if(asteroid_compositor_dispatch_pointer(compositor,&event))++delivered;
 return delivered;
}
uint32_t asteroid_mouse_dropped_events(void){return dropped_events;}
#ifdef ASTEROID_MOUSE_TESTING
void asteroid_mouse_test_reset(uint32_t width,uint32_t height){
 decoder=(asteroid_mouse_decoder_t){.x=(int32_t)(width/2U),.y=(int32_t)(height/2U)};
 screen_width=width;screen_height=height;read_index=write_index=dropped_events=0U;
}
bool asteroid_mouse_test_feed(uint8_t byte,asteroid_pointer_event_t *event){
 if(!asteroid_mouse_decode_byte(&decoder,byte,screen_width,screen_height,event))return false;
 enqueue_event(event);
 return true;
}
#endif

void asteroid_mouse_shutdown(void){
 uint8_t slave_mask=(uint8_t)(inb(PIC2_DATA)|0x10U);
 uint8_t master_mask=inb(PIC1_DATA);
 outb(PIC2_DATA,slave_mask);
 if(slave_mask==0xFFU)master_mask|=0x04U;else master_mask&=(uint8_t)~0x04U;
 outb(PIC1_DATA,master_mask);
 (void)controller_command(0xA7U);
 read_index=write_index=0U;
}
