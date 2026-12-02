/* Host-only adapter for the real esp_new_jpeg API header.
 * Production image wrapper is unchanged. x86/arm64 host libjpeg-turbo supplies
 * JPEG entropy/IDCT instead of pretending to execute Espressif's chip library. */
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <jpeglib.h>
#include "esp_jpeg_dec.h"

typedef struct {struct jpeg_error_mgr standard;jmp_buf jump;} host_error_t;
typedef struct {
 struct jpeg_decompress_struct jpeg;host_error_t error;
 bool created,started;unsigned block_lines;unsigned char row[240*3];
} host_decoder_t;
static void host_error(j_common_ptr common){host_error_t *error=(host_error_t*)common->err;longjmp(error->jump,1);}
jpeg_error_t jpeg_dec_open(jpeg_dec_config_t *config,jpeg_dec_handle_t *out){
 if(!config||!out||config->output_type!=JPEG_PIXEL_FORMAT_RGB565_LE||!config->block_enable)return JPEG_ERR_INVALID_PARAM;
 host_decoder_t *d=calloc(1,sizeof *d);if(!d)return JPEG_ERR_NO_MEM;
 d->jpeg.err=jpeg_std_error(&d->error.standard);d->error.standard.error_exit=host_error;
 if(setjmp(d->error.jump)){free(d);return JPEG_ERR_FAIL;}
 jpeg_create_decompress(&d->jpeg);d->created=true;*out=d;return JPEG_ERR_OK;
}
jpeg_error_t jpeg_dec_parse_header(jpeg_dec_handle_t handle,jpeg_dec_io_t *io,jpeg_dec_header_info_t *info){
 host_decoder_t*d=handle;if(!d||!io||!info||!io->inbuf||io->inbuf_len<=0)return JPEG_ERR_INVALID_PARAM;
 if(setjmp(d->error.jump))return JPEG_ERR_BAD_DATA;
 jpeg_mem_src(&d->jpeg,io->inbuf,(unsigned long)io->inbuf_len);
 if(jpeg_read_header(&d->jpeg,TRUE)!=JPEG_HEADER_OK||d->jpeg.progressive_mode)return JPEG_ERR_BAD_DATA;
 if(d->jpeg.image_width>240||d->jpeg.image_height>320)return JPEG_ERR_INVALID_PARAM;
 info->width=(uint16_t)d->jpeg.image_width;info->height=(uint16_t)d->jpeg.image_height;
 d->jpeg.out_color_space=JCS_RGB;if(!jpeg_start_decompress(&d->jpeg))return JPEG_ERR_FAIL;
 d->block_lines=(unsigned)d->jpeg.max_v_samp_factor*DCTSIZE;
 if(!d->block_lines||d->block_lines>16)return JPEG_ERR_UNSUPPORT_FMT;
 d->started=true;return JPEG_ERR_OK;
}
jpeg_error_t jpeg_dec_get_outbuf_len(jpeg_dec_handle_t handle,int *size){host_decoder_t*d=handle;if(!d||!d->started||!size)return JPEG_ERR_INVALID_PARAM;*size=(int)(d->jpeg.output_width*d->block_lines*2);return JPEG_ERR_OK;}
jpeg_error_t jpeg_dec_get_process_count(jpeg_dec_handle_t handle,int *count){host_decoder_t*d=handle;if(!d||!d->started||!count)return JPEG_ERR_INVALID_PARAM;*count=(int)((d->jpeg.output_height+d->block_lines-1)/d->block_lines);return JPEG_ERR_OK;}
jpeg_error_t jpeg_dec_process(jpeg_dec_handle_t handle,jpeg_dec_io_t *io){
 host_decoder_t*d=handle;if(!d||!d->started||!io||!io->outbuf||((uintptr_t)io->outbuf&15))return JPEG_ERR_INVALID_PARAM;
 if(setjmp(d->error.jump))return JPEG_ERR_BAD_DATA;
 unsigned lines=0;io->out_size=0;
 while(lines<d->block_lines&&d->jpeg.output_scanline<d->jpeg.output_height){
  JSAMPROW row=d->row;if(jpeg_read_scanlines(&d->jpeg,&row,1)!=1)return JPEG_ERR_FAIL;
  for(unsigned x=0;x<d->jpeg.output_width;x++){
   unsigned r=row[x*3],g=row[x*3+1],b=row[x*3+2];
   uint16_t pixel=(uint16_t)((r>>3)<<11|(g>>2)<<5|(b>>3));
   size_t at=((size_t)lines*d->jpeg.output_width+x)*2;
   io->outbuf[at]=(uint8_t)pixel;io->outbuf[at+1]=(uint8_t)(pixel>>8);
  }lines++;
 }
 io->out_size=(int)(lines*d->jpeg.output_width*2);
 if(d->jpeg.output_scanline==d->jpeg.output_height&&!jpeg_finish_decompress(&d->jpeg))return JPEG_ERR_FAIL;
 return lines?JPEG_ERR_OK:JPEG_ERR_FAIL;
}
jpeg_error_t jpeg_dec_close(jpeg_dec_handle_t handle){host_decoder_t*d=handle;if(!d)return JPEG_ERR_INVALID_PARAM;if(d->created)jpeg_destroy_decompress(&d->jpeg);free(d);return JPEG_ERR_OK;}
