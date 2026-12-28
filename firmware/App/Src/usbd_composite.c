#include "usbd_composite.h"
#include <string.h>

#ifndef HOST_TEST
#include "stm32f1xx.h"
#include "usbd_ctlreq.h"
#endif

#define LO8(x) ((uint8_t)((uint16_t)(x) & 0xFFU))
#define HI8(x) ((uint8_t)(((uint16_t)(x) >> 8U) & 0xFFU))

#ifdef HOST_TEST
#define USBD_DESC_ALIGN
#else
#define USBD_DESC_ALIGN __ALIGN_BEGIN
#endif

/* Full-Speed Composite Configuration Descriptor:
 *   IAD 0: CDC ACM (IF 0 Ctrl + IF 1 Data, EP 0x82 / 0x01 / 0x81)
 *   IAD 1: UAC 1.0 Speaker (IF 2 AC + IF 3 AS Alt0/Alt1, EP 0x03 ISO OUT 48kHz 16-bit mono)
 */
USBD_DESC_ALIGN static uint8_t s_comp_cfg_desc[USBD_COMPOSITE_CFG_DESC_SIZE] = {
    /* ---- Configuration Descriptor (9 B) ---- */
    0x09U,                              /* bLength */
    0x02U,                              /* bDescriptorType: Configuration */
    LO8(USBD_COMPOSITE_CFG_DESC_SIZE),  /* wTotalLength (LSB) */
    HI8(USBD_COMPOSITE_CFG_DESC_SIZE),  /* wTotalLength (MSB) */
    0x04U,                              /* bNumInterfaces: 4 (CDC:0,1 + Audio:2,3) */
    0x01U,                              /* bConfigurationValue */
    0x00U,                              /* iConfiguration */
    0xC0U,                              /* bmAttributes: Self-powered */
    0x32U,                              /* bMaxPower: 100 mA */

    /* ---- IAD 0: CDC ACM Function (8 B) ---- */
    0x08U,                              /* bLength */
    0x0BU,                              /* bDescriptorType: INTERFACE_ASSOCIATION */
    USBD_IF_CDC_CTRL,                   /* bFirstInterface */
    0x02U,                              /* bInterfaceCount */
    0x02U,                              /* bFunctionClass: CDC */
    0x02U,                              /* bFunctionSubClass: ACM */
    0x01U,                              /* bFunctionProtocol: AT commands */
    0x00U,                              /* iFunction */

    /* ---- Interface 0: CDC Communication Control (9 B) ---- */
    0x09U,                              /* bLength */
    0x04U,                              /* bDescriptorType: Interface */
    USBD_IF_CDC_CTRL,                   /* bInterfaceNumber */
    0x00U,                              /* bAlternateSetting */
    0x01U,                              /* bNumEndpoints */
    0x02U,                              /* bInterfaceClass: CDC */
    0x02U,                              /* bInterfaceSubClass: ACM */
    0x01U,                              /* bInterfaceProtocol: AT */
    0x00U,                              /* iInterface */

    /* CDC Header Functional Descriptor (5 B) */
    0x05U, 0x24U, 0x00U, 0x10U, 0x01U,

    /* CDC Call Management Functional Descriptor (5 B) */
    0x05U, 0x24U, 0x01U, 0x00U, USBD_IF_CDC_DATA,

    /* CDC ACM Functional Descriptor (4 B) */
    0x04U, 0x24U, 0x02U, 0x02U,

    /* CDC Union Functional Descriptor (5 B) */
    0x05U, 0x24U, 0x06U, USBD_IF_CDC_CTRL, USBD_IF_CDC_DATA,

    /* Endpoint 0x82: CDC Notification Interrupt IN (7 B) */
    0x07U,                              /* bLength */
    0x05U,                              /* bDescriptorType: Endpoint */
    USBD_COMP_CDC_CMD_EP,               /* bEndpointAddress */
    0x03U,                              /* bmAttributes: Interrupt */
    LO8(USBD_COMP_CDC_CMD_MPS),         /* wMaxPacketSize */
    HI8(USBD_COMP_CDC_CMD_MPS),
    0x10U,                              /* bInterval: 16 ms */

    /* ---- Interface 1: CDC Data (9 B) ---- */
    0x09U,                              /* bLength */
    0x04U,                              /* bDescriptorType: Interface */
    USBD_IF_CDC_DATA,                   /* bInterfaceNumber */
    0x00U,                              /* bAlternateSetting */
    0x02U,                              /* bNumEndpoints */
    0x0AU,                              /* bInterfaceClass: CDC Data */
    0x00U,                              /* bInterfaceSubClass */
    0x00U,                              /* bInterfaceProtocol */
    0x00U,                              /* iInterface */

    /* Endpoint 0x01: CDC Bulk OUT (7 B) */
    0x07U, 0x05U, USBD_COMP_CDC_OUT_EP, 0x02U,
    LO8(USBD_COMP_CDC_MPS), HI8(USBD_COMP_CDC_MPS), 0x00U,

    /* Endpoint 0x81: CDC Bulk IN (7 B) */
    0x07U, 0x05U, USBD_COMP_CDC_IN_EP, 0x02U,
    LO8(USBD_COMP_CDC_MPS), HI8(USBD_COMP_CDC_MPS), 0x00U,

    /* ---- IAD 1: UAC 1.0 Audio Speaker Function (8 B) ---- */
    0x08U,                              /* bLength */
    0x0BU,                              /* bDescriptorType: INTERFACE_ASSOCIATION */
    USBD_IF_AUDIO_CTRL,                 /* bFirstInterface */
    0x02U,                              /* bInterfaceCount */
    0x01U,                              /* bFunctionClass: Audio */
    0x00U,                              /* bFunctionSubClass */
    0x00U,                              /* bFunctionProtocol */
    0x00U,                              /* iFunction */

    /* ---- Interface 2: Standard Audio Control Interface (9 B) ---- */
    0x09U,                              /* bLength */
    0x04U,                              /* bDescriptorType: Interface */
    USBD_IF_AUDIO_CTRL,                 /* bInterfaceNumber */
    0x00U,                              /* bAlternateSetting */
    0x00U,                              /* bNumEndpoints */
    0x01U,                              /* bInterfaceClass: Audio */
    0x01U,                              /* bInterfaceSubClass: Audio Control */
    0x00U,                              /* bInterfaceProtocol */
    0x00U,                              /* iInterface */

    /* Class-Specific AC Interface Header Descriptor (9 B) */
    0x09U,                              /* bLength */
    0x24U,                              /* bDescriptorType: CS_INTERFACE */
    0x01U,                              /* bDescriptorSubtype: HEADER */
    0x00U, 0x01U,                       /* bcdADC: 1.00 */
    LO8(USBD_UAC_AC_TOTAL_LEN),         /* wTotalLength: 39 B */
    HI8(USBD_UAC_AC_TOTAL_LEN),
    0x01U,                              /* bInCollection: 1 AS interface */
    USBD_IF_AUDIO_STREAM,               /* baInterfaceNr(1): IF 3 */

    /* AC Input Terminal Descriptor: USB Streaming Mono (12 B) */
    0x0CU,                              /* bLength */
    0x24U,                              /* bDescriptorType: CS_INTERFACE */
    0x02U,                              /* bDescriptorSubtype: INPUT_TERMINAL */
    UAC_ENTITY_INPUT_TERM,              /* bTerminalID: 1 */
    0x01U, 0x01U,                       /* wTerminalType: 0x0101 (USB Streaming) */
    0x00U,                              /* bAssocTerminal */
    0x01U,                              /* bNrChannels: 1 (Mono) */
    0x00U, 0x00U,                       /* wChannelConfig: Mono */
    0x00U,                              /* iChannelNames */
    0x00U,                              /* iTerminal */

    /* AC Feature Unit Descriptor: Master Mute + Volume (9 B) */
    0x09U,                              /* bLength */
    0x24U,                              /* bDescriptorType: CS_INTERFACE */
    0x06U,                              /* bDescriptorSubtype: FEATURE_UNIT */
    UAC_ENTITY_FEATURE_UNIT,            /* bUnitID: 2 */
    UAC_ENTITY_INPUT_TERM,              /* bSourceID: 1 */
    0x01U,                              /* bControlSize: 1 byte */
    0x03U,                              /* bmaControls(0): Master Mute (b0) + Volume (b1) */
    0x00U,                              /* bmaControls(1): Channel 1 none */
    0x00U,                              /* iFeature */

    /* AC Output Terminal Descriptor: Speaker (9 B) */
    0x09U,                              /* bLength */
    0x24U,                              /* bDescriptorType: CS_INTERFACE */
    0x03U,                              /* bDescriptorSubtype: OUTPUT_TERMINAL */
    UAC_ENTITY_OUTPUT_TERM,             /* bTerminalID: 3 */
    0x01U, 0x03U,                       /* wTerminalType: 0x0301 (Speaker) */
    0x00U,                              /* bAssocTerminal */
    UAC_ENTITY_FEATURE_UNIT,            /* bSourceID: 2 */
    0x00U,                              /* iTerminal */

    /* ---- Interface 3 Alt 0: Audio Streaming Zero Bandwidth (9 B) ---- */
    0x09U,                              /* bLength */
    0x04U,                              /* bDescriptorType: Interface */
    USBD_IF_AUDIO_STREAM,               /* bInterfaceNumber */
    0x00U,                              /* bAlternateSetting: 0 */
    0x00U,                              /* bNumEndpoints: 0 */
    0x01U,                              /* bInterfaceClass: Audio */
    0x02U,                              /* bInterfaceSubClass: Audio Streaming */
    0x00U,                              /* bInterfaceProtocol */
    0x00U,                              /* iInterface */

    /* ---- Interface 3 Alt 1: Audio Streaming Active (9 B) ---- */
    0x09U,                              /* bLength */
    0x04U,                              /* bDescriptorType: Interface */
    USBD_IF_AUDIO_STREAM,               /* bInterfaceNumber */
    0x01U,                              /* bAlternateSetting: 1 */
    0x01U,                              /* bNumEndpoints: 1 */
    0x01U,                              /* bInterfaceClass: Audio */
    0x02U,                              /* bInterfaceSubClass: Audio Streaming */
    0x00U,                              /* bInterfaceProtocol */
    0x00U,                              /* iInterface */

    /* Class-Specific AS General Interface Descriptor (7 B) */
    0x07U,                              /* bLength */
    0x24U,                              /* bDescriptorType: CS_INTERFACE */
    0x01U,                              /* bDescriptorSubtype: AS_GENERAL */
    UAC_ENTITY_INPUT_TERM,              /* bTerminalLink: 1 */
    0x01U,                              /* bDelay: 1 frame */
    0x01U, 0x00U,                       /* wFormatTag: 0x0001 (PCM) */

    /* Class-Specific AS Format Type I Descriptor: 48 kHz 16-bit Mono (11 B) */
    0x0BU,                              /* bLength */
    0x24U,                              /* bDescriptorType: CS_INTERFACE */
    0x02U,                              /* bDescriptorSubtype: FORMAT_TYPE */
    0x01U,                              /* bFormatType: FORMAT_TYPE_I */
    0x01U,                              /* bNrChannels: 1 (Mono) */
    0x02U,                              /* bSubFrameSize: 2 bytes */
    0x10U,                              /* bBitResolution: 16 bits */
    0x01U,                              /* bSamFreqType: 1 discrete frequency */
    (uint8_t)(AUDIO_SAMPLE_RATE_HZ & 0xFFU),
    (uint8_t)((AUDIO_SAMPLE_RATE_HZ >> 8U) & 0xFFU),
    (uint8_t)((AUDIO_SAMPLE_RATE_HZ >> 16U) & 0xFFU),

    /* Standard AS Isochronous Audio Data Endpoint Descriptor (9 B) */
    0x09U,                              /* bLength (UAC 1.0 audio EP = 9 B) */
    0x05U,                              /* bDescriptorType: Endpoint */
    USBD_COMP_AUDIO_OUT_EP,             /* bEndpointAddress: EP3 OUT */
    0x09U,                              /* bmAttributes: Isochronous + Adaptive + Data */
    LO8(USBD_COMP_AUDIO_MPS),           /* wMaxPacketSize: 96 B */
    HI8(USBD_COMP_AUDIO_MPS),
    0x01U,                              /* bInterval: 1 ms */
    0x00U,                              /* bRefresh */
    0x00U,                              /* bSynchAddress */

    /* Class-Specific AS Isochronous Audio Data Endpoint Descriptor (7 B) */
    0x07U,                              /* bLength */
    0x25U,                              /* bDescriptorType: CS_ENDPOINT */
    0x01U,                              /* bDescriptorSubtype: EP_GENERAL */
    0x00U,                              /* bmAttributes */
    0x00U,                              /* bLockDelayUnits */
    0x00U, 0x00U,                       /* wLockDelay */
};

const uint8_t *usbd_composite_get_cfg_desc_ro(uint16_t *length) {
  if (length) {
    *length = (uint16_t)sizeof(s_comp_cfg_desc);
  }
  return s_comp_cfg_desc;
}

#ifndef HOST_TEST

static USBD_Composite_HandleTypeDef g_comp_handle;

__ALIGN_BEGIN static uint8_t s_dev_qual_desc[USB_LEN_DEV_QUALIFIER_DESC] __ALIGN_END = {
    USB_LEN_DEV_QUALIFIER_DESC,
    USB_DESC_TYPE_DEVICE_QUALIFIER,
    0x00U, 0x02U,
    0xEFU, 0x02U, 0x01U,
    0x40U, 0x01U, 0x00U,
};

static void audio_stream_set_alt(USBD_HandleTypeDef *pdev, USBD_Composite_HandleTypeDef *h,
                                 uint8_t alt) {
  if (alt == 1U) {
    if (h->audio_alt == 1U) {
      USBD_LL_CloseEP(pdev, USBD_COMP_AUDIO_OUT_EP);
    }
    h->audio_alt = 1U;
    USBD_LL_OpenEP(pdev, USBD_COMP_AUDIO_OUT_EP, USBD_EP_TYPE_ISOC, USBD_COMP_AUDIO_MPS);
    pdev->ep_out[USBD_COMP_AUDIO_OUT_EP & 0xFU].is_used = 1U;
    audio_usb_stream_open();
    USBD_LL_PrepareReceive(pdev, USBD_COMP_AUDIO_OUT_EP, h->audio_rx_pkt, USBD_COMP_AUDIO_MPS);
    USB->CNTR |= USB_CNTR_SOFM;
  } else {
    USB->CNTR &= (uint16_t)~USB_CNTR_SOFM;
    if (h->audio_alt != 0U) {
      USBD_LL_CloseEP(pdev, USBD_COMP_AUDIO_OUT_EP);
      pdev->ep_out[USBD_COMP_AUDIO_OUT_EP & 0xFU].is_used = 0U;
      h->audio_alt = 0U;
    }
    audio_usb_stream_close();
  }
}

static uint8_t comp_init(USBD_HandleTypeDef *pdev, uint8_t cfgidx) {
  (void)cfgidx;
  memset(&g_comp_handle, 0, sizeof(g_comp_handle));
  g_comp_handle.cdc_cmd_opcode = 0xFFU;
  pdev->pClassData = &g_comp_handle;

  /* Open CDC endpoints */
  USBD_LL_OpenEP(pdev, USBD_COMP_CDC_IN_EP, USBD_EP_TYPE_BULK, USBD_COMP_CDC_MPS);
  pdev->ep_in[USBD_COMP_CDC_IN_EP & 0xFU].is_used = 1U;

  USBD_LL_OpenEP(pdev, USBD_COMP_CDC_OUT_EP, USBD_EP_TYPE_BULK, USBD_COMP_CDC_MPS);
  pdev->ep_out[USBD_COMP_CDC_OUT_EP & 0xFU].is_used = 1U;

  USBD_LL_OpenEP(pdev, USBD_COMP_CDC_CMD_EP, USBD_EP_TYPE_INTR, USBD_COMP_CDC_CMD_MPS);
  pdev->ep_in[USBD_COMP_CDC_CMD_EP & 0xFU].is_used = 1U;

  /* Audio streaming starts at Alt 0 (zero bandwidth) */
  g_comp_handle.audio_alt = 0U;
  audio_usb_stream_close();

  if (pdev->pUserData != NULL) {
    ((USBD_CDC_ItfTypeDef *)pdev->pUserData)->Init();
  }

  g_comp_handle.cdc_tx_state = 0U;
  g_comp_handle.cdc_rx_state = 0U;
  if (g_comp_handle.cdc_rx_buf != NULL) {
    USBD_LL_PrepareReceive(pdev, USBD_COMP_CDC_OUT_EP, g_comp_handle.cdc_rx_buf, USBD_COMP_CDC_MPS);
  }
  return (uint8_t)USBD_OK;
}

static uint8_t comp_deinit(USBD_HandleTypeDef *pdev, uint8_t cfgidx) {
  (void)cfgidx;
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;

  /* Stop audio first */
  USB->CNTR &= (uint16_t)~USB_CNTR_SOFM;
  if (h != NULL && h->audio_alt != 0U) {
    USBD_LL_CloseEP(pdev, USBD_COMP_AUDIO_OUT_EP);
    pdev->ep_out[USBD_COMP_AUDIO_OUT_EP & 0xFU].is_used = 0U;
    h->audio_alt = 0U;
  }
  audio_usb_stream_close();

  /* Close CDC endpoints */
  USBD_LL_CloseEP(pdev, USBD_COMP_CDC_IN_EP);
  pdev->ep_in[USBD_COMP_CDC_IN_EP & 0xFU].is_used = 0U;

  USBD_LL_CloseEP(pdev, USBD_COMP_CDC_OUT_EP);
  pdev->ep_out[USBD_COMP_CDC_OUT_EP & 0xFU].is_used = 0U;

  USBD_LL_CloseEP(pdev, USBD_COMP_CDC_CMD_EP);
  pdev->ep_in[USBD_COMP_CDC_CMD_EP & 0xFU].is_used = 0U;

  if (pdev->pClassData != NULL) {
    if (pdev->pUserData != NULL) {
      ((USBD_CDC_ItfTypeDef *)pdev->pUserData)->DeInit();
    }
    pdev->pClassData = NULL;
  }
  return (uint8_t)USBD_OK;
}

static uint8_t handle_audio_fu_req(USBD_HandleTypeDef *pdev, USBD_Composite_HandleTypeDef *h,
                                   USBD_SetupReqTypedef *req) {
  uint8_t cs = HIBYTE(req->wValue);
  uint8_t ch = LOBYTE(req->wValue);

  /* Master channel (0) or mono channel (1) */
  if (ch > 1U) {
    USBD_CtlError(pdev, req);
    return (uint8_t)USBD_FAIL;
  }

  if (cs == UAC_FU_MUTE_CONTROL) {
    if (req->bRequest == UAC_REQ_GET_CUR && req->wLength >= 1U) {
      h->audio_ctrl_buf[0] = audio_get_mute() ? 1U : 0U;
      USBD_CtlSendData(pdev, h->audio_ctrl_buf, 1U);
      return (uint8_t)USBD_OK;
    }
    if (req->bRequest == UAC_REQ_SET_CUR && req->wLength == 1U) {
      h->ep0_target = COMP_EP0_AUDIO_MUTE;
      USBD_CtlPrepareRx(pdev, h->audio_ctrl_buf, 1U);
      return (uint8_t)USBD_OK;
    }
  } else if (cs == UAC_FU_VOLUME_CONTROL) {
    int16_t val = 0;
    if (req->bRequest == UAC_REQ_SET_CUR && req->wLength == 2U) {
      h->ep0_target = COMP_EP0_AUDIO_VOL;
      USBD_CtlPrepareRx(pdev, h->audio_ctrl_buf, 2U);
      return (uint8_t)USBD_OK;
    }
    if (req->wLength >= 2U) {
      if (req->bRequest == UAC_REQ_GET_CUR) {
        val = audio_get_volume_q8();
      } else if (req->bRequest == UAC_REQ_GET_MIN) {
        val = AUDIO_VOL_MIN_Q8;
      } else if (req->bRequest == UAC_REQ_GET_MAX) {
        val = AUDIO_VOL_MAX_Q8;
      } else if (req->bRequest == UAC_REQ_GET_RES) {
        val = AUDIO_VOL_RES_Q8;
      } else {
        USBD_CtlError(pdev, req);
        return (uint8_t)USBD_FAIL;
      }
      h->audio_ctrl_buf[0] = (uint8_t)((uint16_t)val & 0xFFU);
      h->audio_ctrl_buf[1] = (uint8_t)(((uint16_t)val >> 8U) & 0xFFU);
      USBD_CtlSendData(pdev, h->audio_ctrl_buf, 2U);
      return (uint8_t)USBD_OK;
    }
  }

  USBD_CtlError(pdev, req);
  return (uint8_t)USBD_FAIL;
}

static uint8_t comp_setup(USBD_HandleTypeDef *pdev, USBD_SetupReqTypedef *req) {
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;
  if (h == NULL) {
    USBD_CtlError(pdev, req);
    return (uint8_t)USBD_FAIL;
  }

  uint8_t req_type = req->bmRequest & USB_REQ_TYPE_MASK;
  uint8_t recip = req->bmRequest & USB_REQ_RECIPIENT_MASK;
  uint8_t if_num = LOBYTE(req->wIndex);
  uint16_t status_info = 0U;

  /* Endpoint class request (e.g. UAC sampling frequency check on EP 0x03) */
  if (recip == USB_REQ_RECIPIENT_ENDPOINT && req_type == USB_REQ_TYPE_CLASS) {
    if (LOBYTE(req->wIndex) == USBD_COMP_AUDIO_OUT_EP &&
        HIBYTE(req->wValue) == UAC_EP_SAMPLING_FREQ_CTRL) {
      if (req->bRequest == UAC_REQ_GET_CUR && req->wLength >= 3U) {
        h->audio_ctrl_buf[0] = (uint8_t)(AUDIO_SAMPLE_RATE_HZ & 0xFFU);
        h->audio_ctrl_buf[1] = (uint8_t)((AUDIO_SAMPLE_RATE_HZ >> 8U) & 0xFFU);
        h->audio_ctrl_buf[2] = (uint8_t)((AUDIO_SAMPLE_RATE_HZ >> 16U) & 0xFFU);
        USBD_CtlSendData(pdev, h->audio_ctrl_buf, 3U);
        return (uint8_t)USBD_OK;
      }
      if (req->bRequest == UAC_REQ_SET_CUR && req->wLength == 3U) {
        h->ep0_target = COMP_EP0_AUDIO_FREQ;
        USBD_CtlPrepareRx(pdev, h->audio_ctrl_buf, 3U);
        return (uint8_t)USBD_OK;
      }
    }
    USBD_CtlError(pdev, req);
    return (uint8_t)USBD_FAIL;
  }

  if (req_type == USB_REQ_TYPE_CLASS) {
    /* Audio Control Interface (IF 2) */
    if (if_num == USBD_IF_AUDIO_CTRL) {
      if (HIBYTE(req->wIndex) == UAC_ENTITY_FEATURE_UNIT) {
        return handle_audio_fu_req(pdev, h, req);
      }
      USBD_CtlError(pdev, req);
      return (uint8_t)USBD_FAIL;
    }

    /* CDC Interfaces (IF 0 / IF 1) */
    if (if_num == USBD_IF_CDC_CTRL || if_num == USBD_IF_CDC_DATA) {
      if (req->wLength != 0U) {
        uint16_t len = req->wLength;
        if (len > sizeof(h->cdc_ctrl_data)) {
          len = (uint16_t)sizeof(h->cdc_ctrl_data);
        }
        if ((req->bmRequest & 0x80U) != 0U) {
          if (pdev->pUserData != NULL) {
            ((USBD_CDC_ItfTypeDef *)pdev->pUserData)->Control(
                req->bRequest, (uint8_t *)(void *)h->cdc_ctrl_data, len);
          }
          USBD_CtlSendData(pdev, (uint8_t *)(void *)h->cdc_ctrl_data, len);
        } else {
          h->cdc_cmd_opcode = req->bRequest;
          h->cdc_cmd_len = (uint8_t)len;
          h->ep0_target = COMP_EP0_CDC;
          USBD_CtlPrepareRx(pdev, (uint8_t *)(void *)h->cdc_ctrl_data, len);
        }
      } else {
        if (pdev->pUserData != NULL) {
          ((USBD_CDC_ItfTypeDef *)pdev->pUserData)->Control(
              req->bRequest, (uint8_t *)(void *)req, 0U);
        }
      }
      return (uint8_t)USBD_OK;
    }

    USBD_CtlError(pdev, req);
    return (uint8_t)USBD_FAIL;
  }

  if (req_type == USB_REQ_TYPE_STANDARD) {
    switch (req->bRequest) {
      case USB_REQ_GET_STATUS:
        if (pdev->dev_state == USBD_STATE_CONFIGURED) {
          USBD_CtlSendData(pdev, (uint8_t *)(void *)&status_info, 2U);
          return (uint8_t)USBD_OK;
        }
        break;

      case USB_REQ_GET_INTERFACE:
        if (pdev->dev_state == USBD_STATE_CONFIGURED) {
          uint8_t alt = (if_num == USBD_IF_AUDIO_STREAM) ? h->audio_alt : 0U;
          h->audio_ctrl_buf[0] = alt;
          USBD_CtlSendData(pdev, h->audio_ctrl_buf, 1U);
          return (uint8_t)USBD_OK;
        }
        break;

      case USB_REQ_SET_INTERFACE:
        if (pdev->dev_state == USBD_STATE_CONFIGURED) {
          if (if_num == USBD_IF_AUDIO_STREAM) {
            if (req->wValue <= 1U) {
              audio_stream_set_alt(pdev, h, (uint8_t)req->wValue);
              return (uint8_t)USBD_OK;
            }
          } else if (req->wValue == 0U) {
            return (uint8_t)USBD_OK;
          }
        }
        break;

      default:
        break;
    }
  }

  USBD_CtlError(pdev, req);
  return (uint8_t)USBD_FAIL;
}

static uint8_t comp_ep0_rx_ready(USBD_HandleTypeDef *pdev) {
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;
  if (h == NULL) {
    return (uint8_t)USBD_OK;
  }

  switch (h->ep0_target) {
    case COMP_EP0_CDC:
      if (pdev->pUserData != NULL && h->cdc_cmd_opcode != 0xFFU) {
        ((USBD_CDC_ItfTypeDef *)pdev->pUserData)->Control(
            h->cdc_cmd_opcode, (uint8_t *)(void *)h->cdc_ctrl_data, h->cdc_cmd_len);
        h->cdc_cmd_opcode = 0xFFU;
      }
      break;

    case COMP_EP0_AUDIO_MUTE:
      audio_set_mute(h->audio_ctrl_buf[0] != 0U);
      break;

    case COMP_EP0_AUDIO_VOL: {
      int16_t vol = (int16_t)((uint16_t)h->audio_ctrl_buf[0] |
                              ((uint16_t)h->audio_ctrl_buf[1] << 8U));
      audio_set_volume_q8(vol);
      break;
    }

    case COMP_EP0_AUDIO_FREQ:
      /* Fixed 48 kHz device: accept cleanly */
      break;

    default:
      break;
  }

  h->ep0_target = COMP_EP0_NONE;
  return (uint8_t)USBD_OK;
}

static uint8_t comp_data_in(USBD_HandleTypeDef *pdev, uint8_t epnum) {
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;
  PCD_HandleTypeDef *hpcd = (PCD_HandleTypeDef *)pdev->pData;
  if (h == NULL) {
    return (uint8_t)USBD_FAIL;
  }

  if (epnum == (USBD_COMP_CDC_IN_EP & 0x7FU)) {
    if (pdev->ep_in[epnum].total_length > 0U &&
        (pdev->ep_in[epnum].total_length % hpcd->IN_ep[epnum].maxpacket) == 0U) {
      pdev->ep_in[epnum].total_length = 0U;
      USBD_LL_Transmit(pdev, epnum, NULL, 0U);
    } else {
      h->cdc_tx_state = 0U;
    }
  }
  return (uint8_t)USBD_OK;
}

static uint8_t comp_data_out(USBD_HandleTypeDef *pdev, uint8_t epnum) {
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;
  if (h == NULL) {
    return (uint8_t)USBD_FAIL;
  }

  if (epnum == (USBD_COMP_AUDIO_OUT_EP & 0x7FU)) {
    uint16_t rx_len = (uint16_t)USBD_LL_GetRxDataSize(pdev, epnum);
    if (h->audio_alt == 1U) {
      audio_usb_rx_pcm(h->audio_rx_pkt, rx_len);
      USBD_LL_PrepareReceive(pdev, USBD_COMP_AUDIO_OUT_EP, h->audio_rx_pkt, USBD_COMP_AUDIO_MPS);
    }
    return (uint8_t)USBD_OK;
  }

  if (epnum == (USBD_COMP_CDC_OUT_EP & 0x7FU)) {
    h->cdc_rx_len = USBD_LL_GetRxDataSize(pdev, epnum);
    if (pdev->pUserData != NULL && h->cdc_rx_buf != NULL) {
      ((USBD_CDC_ItfTypeDef *)pdev->pUserData)->Receive(h->cdc_rx_buf, &h->cdc_rx_len);
    }
    return (uint8_t)USBD_OK;
  }

  return (uint8_t)USBD_OK;
}

static uint8_t comp_sof(USBD_HandleTypeDef *pdev) {
  (void)pdev;
  audio_usb_sof_tick();
  return (uint8_t)USBD_OK;
}

static uint8_t *comp_get_cfg_desc(uint16_t *length) {
  *length = (uint16_t)sizeof(s_comp_cfg_desc);
  return s_comp_cfg_desc;
}

static uint8_t *comp_get_dev_qual_desc(uint16_t *length) {
  *length = (uint16_t)sizeof(s_dev_qual_desc);
  return s_dev_qual_desc;
}

USBD_ClassTypeDef USBD_Composite = {
    comp_init,
    comp_deinit,
    comp_setup,
    NULL,
    comp_ep0_rx_ready,
    comp_data_in,
    comp_data_out,
    comp_sof,
    NULL,
    NULL,
    comp_get_cfg_desc,
    comp_get_cfg_desc,
    comp_get_cfg_desc,
    comp_get_dev_qual_desc,
};

uint8_t USBD_Composite_RegisterCDCInterface(USBD_HandleTypeDef *pdev, USBD_CDC_ItfTypeDef *fops) {
  if (fops == NULL) {
    return (uint8_t)USBD_FAIL;
  }
  pdev->pUserData = fops;
  return (uint8_t)USBD_OK;
}

uint8_t USBD_Composite_CDC_SetTxBuffer(USBD_HandleTypeDef *pdev, uint8_t *pbuff, uint16_t length) {
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;
  if (h == NULL) return (uint8_t)USBD_FAIL;
  h->cdc_tx_buf = pbuff;
  h->cdc_tx_len = length;
  return (uint8_t)USBD_OK;
}

uint8_t USBD_Composite_CDC_SetRxBuffer(USBD_HandleTypeDef *pdev, uint8_t *pbuff) {
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;
  if (h == NULL) return (uint8_t)USBD_FAIL;
  h->cdc_rx_buf = pbuff;
  return (uint8_t)USBD_OK;
}

uint8_t USBD_Composite_CDC_TransmitPacket(USBD_HandleTypeDef *pdev) {
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;
  if (h == NULL) return (uint8_t)USBD_FAIL;
  if (h->cdc_tx_state != 0U) return (uint8_t)USBD_BUSY;

  h->cdc_tx_state = 1U;
  pdev->ep_in[USBD_COMP_CDC_IN_EP & 0xFU].total_length = h->cdc_tx_len;
  USBD_LL_Transmit(pdev, USBD_COMP_CDC_IN_EP, h->cdc_tx_buf, (uint16_t)h->cdc_tx_len);
  return (uint8_t)USBD_OK;
}

uint8_t USBD_Composite_CDC_ReceivePacket(USBD_HandleTypeDef *pdev) {
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;
  if (h == NULL) return (uint8_t)USBD_FAIL;
  USBD_LL_PrepareReceive(pdev, USBD_COMP_CDC_OUT_EP, h->cdc_rx_buf, USBD_COMP_CDC_MPS);
  return (uint8_t)USBD_OK;
}

uint8_t USBD_Composite_CDC_IsTxBusy(USBD_HandleTypeDef *pdev) {
  USBD_Composite_HandleTypeDef *h = (USBD_Composite_HandleTypeDef *)pdev->pClassData;
  if (h == NULL) return 1U;
  return (h->cdc_tx_state != 0U) ? 1U : 0U;
}

#endif /* !HOST_TEST */
