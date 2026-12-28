/**
 * @file usbd_composite.h
 * @brief Composite USB Full-Speed class: CDC ACM (Virtual COM) + UAC 1.0 Speaker.
 */
#ifndef USBD_COMPOSITE_H
#define USBD_COMPOSITE_H

#include <stdint.h>
#include "audio_player.h"

/* Interface indices */
#define USBD_IF_CDC_CTRL          0U
#define USBD_IF_CDC_DATA          1U
#define USBD_IF_AUDIO_CTRL        2U
#define USBD_IF_AUDIO_STREAM      3U

/* Endpoint addresses */
#define USBD_COMP_CDC_IN_EP       0x81U
#define USBD_COMP_CDC_OUT_EP      0x01U
#define USBD_COMP_CDC_CMD_EP      0x82U
#define USBD_COMP_AUDIO_OUT_EP    0x03U

/* Endpoint max packet sizes */
#define USBD_COMP_CDC_MPS         64U
#define USBD_COMP_CDC_CMD_MPS     8U
#define USBD_COMP_AUDIO_MPS       AUDIO_USB_PKT_BYTES /* 96 B (48 kHz 16-bit mono) */

/* UAC 1.0 entity IDs & requests */
#define UAC_ENTITY_INPUT_TERM     0x01U
#define UAC_ENTITY_FEATURE_UNIT   0x02U
#define UAC_ENTITY_OUTPUT_TERM    0x03U

#define UAC_REQ_SET_CUR           0x01U
#define UAC_REQ_GET_CUR           0x81U
#define UAC_REQ_GET_MIN           0x82U
#define UAC_REQ_GET_MAX           0x83U
#define UAC_REQ_GET_RES           0x84U

#define UAC_FU_MUTE_CONTROL       0x01U
#define UAC_FU_VOLUME_CONTROL     0x02U
#define UAC_EP_SAMPLING_FREQ_CTRL 0x01U

/* Configuration descriptor total size (verified by host unit test) */
#define USBD_COMPOSITE_CFG_DESC_SIZE 183U
#define USBD_UAC_AC_TOTAL_LEN        39U

/* Exposed descriptor getter for host unit-test verification */
const uint8_t *usbd_composite_get_cfg_desc_ro(uint16_t *length);

#ifndef HOST_TEST
#include "usbd_core.h"
#include "usbd_cdc.h"

typedef enum {
  COMP_EP0_NONE = 0,
  COMP_EP0_CDC,
  COMP_EP0_AUDIO_MUTE,
  COMP_EP0_AUDIO_VOL,
  COMP_EP0_AUDIO_FREQ,
} UsbdCompEp0Target_t;

typedef struct {
  /* CDC state */
  uint32_t cdc_ctrl_data[CDC_DATA_FS_MAX_PACKET_SIZE / 4U];
  uint8_t  cdc_cmd_opcode;
  uint8_t  cdc_cmd_len;
  uint8_t *cdc_rx_buf;
  uint8_t *cdc_tx_buf;
  uint32_t cdc_rx_len;
  uint32_t cdc_tx_len;
  volatile uint32_t cdc_tx_state;
  volatile uint32_t cdc_rx_state;

  /* Audio UAC 1.0 state */
  uint8_t  audio_rx_pkt[USBD_COMP_AUDIO_MPS] __attribute__((aligned(4)));
  uint8_t  audio_ctrl_buf[4];
  uint8_t  audio_alt;

  /* Shared EP0 RX routing */
  UsbdCompEp0Target_t ep0_target;
} USBD_Composite_HandleTypeDef;

extern USBD_ClassTypeDef USBD_Composite;

uint8_t USBD_Composite_RegisterCDCInterface(USBD_HandleTypeDef *pdev, USBD_CDC_ItfTypeDef *fops);
uint8_t USBD_Composite_CDC_SetTxBuffer(USBD_HandleTypeDef *pdev, uint8_t *pbuff, uint16_t length);
uint8_t USBD_Composite_CDC_SetRxBuffer(USBD_HandleTypeDef *pdev, uint8_t *pbuff);
uint8_t USBD_Composite_CDC_TransmitPacket(USBD_HandleTypeDef *pdev);
uint8_t USBD_Composite_CDC_ReceivePacket(USBD_HandleTypeDef *pdev);
uint8_t USBD_Composite_CDC_IsTxBusy(USBD_HandleTypeDef *pdev);
#endif

#endif /* USBD_COMPOSITE_H */
