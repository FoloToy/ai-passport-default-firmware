#include "passport_card_receiver.h"
#include <string.h>
static void notify(card_rx_t *r, uint8_t type, int status) {
  if (r->connected && r->ops.notify)
    r->ops.notify(r->ops.user, type, (uint8_t)status);
}
static void changed(card_rx_t *r) {
  if (r->ops.changed)
    r->ops.changed(r->ops.user);
}
void card_rx_init(card_rx_t *r, card_store_t *s, const card_profile_t *p,
                  card_rx_ops_t o) {
  memset(r, 0, sizeof *r);
  r->store = s;
  r->ops = o;
  if (p)
    r->profile = *p;
}
void card_rx_connect(card_rx_t *r) {
  r->connected = true;
  if (!++r->session)
    ++r->session;
  memset(&r->frame, 0, sizeof r->frame);
  changed(r);
}
void card_rx_disconnect(card_rx_t *r) {
  r->connected = false;
  if (!++r->session)
    ++r->session;
  r->receiving = false;
  r->score_receiving = false;
  r->score_total = r->score_written = 0;
  r->pending_photo = 0;
  memset(&r->frame, 0, sizeof r->frame);
  if (!r->decoding)
    card_store_abort(r->store);
  changed(r);
}
static void dispatch(card_rx_t *r, uint8_t type, const uint8_t *p, size_t n) {
  if (type == 1) {
    card_profile_t next = r->profile;
    int status = card_config(&next, p, n);
    if (status == CARD_DONE) {
      if ((r->receiving || r->decoding) && next.img_mode != r->profile.img_mode)
        status = CARD_BUSY;
      else if (!r->ops.save_profile || !r->ops.save_profile(r->ops.user, &next))
        status = CARD_STORAGE;
      else {
        r->profile = next;
        changed(r);
      }
    }
    notify(r, 1, status);
    return;
  }
  if (type == CARD_TYPE_SCORE) {
    if (!r->ops.save_score) {
      notify(r, CARD_TYPE_SCORE, CARD_UNSUPPORTED);
      return;
    }
    if (!n) {
      notify(r, CARD_TYPE_SCORE, CARD_SEQUENCE);
      return;
    }
    uint8_t op = p[0];
    int status = CARD_SEQUENCE;
    if (op == 0) {
      if (r->receiving || r->decoding || r->pending_photo || r->score_receiving) {
        notify(r, CARD_TYPE_SCORE, CARD_BUSY);
        return;
      }
      if (n != 3) {
        notify(r, CARD_TYPE_SCORE, CARD_SEQUENCE);
        return;
      }
      uint16_t total = (uint16_t)((unsigned)p[1] | (unsigned)p[2] << 8);
      if (!total)
        status = CARD_FORMAT;
      else if (total > P_RTTTL_MAX)
        status = CARD_TOO_LONG;
      else {
        r->score_receiving = true;
        r->score_total = total;
        r->score_written = 0;
        status = CARD_ACK;
      }
    } else if (op == 1) {
      if (r->score_receiving) {
        size_t chunk = n - 1;
        if (chunk > (size_t)(r->score_total - r->score_written))
          status = CARD_TOO_LONG;
        else {
          if (chunk)
            memcpy(r->score_buf + r->score_written, p + 1, chunk);
          r->score_written = (uint16_t)(r->score_written + chunk);
          status = CARD_ACK;
        }
      }
    } else if (op == 2 && n == 1 && r->score_receiving) {
      r->score_receiving = false;
      if (r->score_written != r->score_total) {
        status = CARD_INCOMPLETE;
      } else {
        bool has_notes = false;
        if (!p_rtttl_valid(r->score_buf, r->score_written, &has_notes)) {
          status = CARD_FORMAT;
        } else if (!r->ops.save_score(r->ops.user,
                                      has_notes ? r->score_buf : "",
                                      has_notes ? r->score_written : 0)) {
          status = CARD_STORAGE;
        } else {
          status = CARD_DONE;
        }
      }
      r->score_total = r->score_written = 0;
    }
    if (status != CARD_ACK && status != CARD_DONE) {
      r->score_receiving = false;
      r->score_total = r->score_written = 0;
    }
    notify(r, CARD_TYPE_SCORE, status);
    if (op != 1 || status != CARD_ACK)
      changed(r);
    return;
  }
  if (type == CARD_TYPE_CONTROL) {
    if (!n) {
      notify(r, CARD_TYPE_CONTROL, CARD_SEQUENCE);
      return;
    }
    if (n != 1 || p[0] != CARD_CONTROL_ENTER_INSTALLER || !r->ops.enter_installer) {
      notify(r, CARD_TYPE_CONTROL, CARD_UNSUPPORTED);
      return;
    }
    if (r->receiving || r->decoding || r->pending_photo || r->score_receiving) {
      notify(r, CARD_TYPE_CONTROL, CARD_BUSY);
      return;
    }
    notify(r, CARD_TYPE_CONTROL, CARD_DONE);
    r->ops.enter_installer(r->ops.user);
    return;
  }
  if (type != 2) {
    notify(r, type, CARD_UNSUPPORTED);
    return;
  }
  if (!n) {
    notify(r, 2, CARD_SEQUENCE);
    return;
  }
  uint8_t op = p[0];
  int status = CARD_SEQUENCE;
  if (op == 0) {
    if (r->receiving || r->decoding || r->pending_photo || r->score_receiving) {
      notify(r, 2, CARD_BUSY);
      return;
    }
    if (n != 5) {
      notify(r, 2, CARD_SEQUENCE);
      return;
    }
    uint32_t total = (uint32_t)p[1] | (uint32_t)p[2] << 8 |
                     (uint32_t)p[3] << 16 | (uint32_t)p[4] << 24;
    r->avatar = r->profile.img_mode == 0;
    status = card_store_begin(r->store, total, r->avatar);
    if (status == CARD_ACK)
      r->receiving = true;
  } else if (op == 1) {
    if (r->receiving)
      status = card_store_append(r->store, p + 1, n - 1);
  } else if (op == 2 && n == 1 && r->receiving) {
    r->receiving = false;
    if (r->store->written == r->store->total) {
      const uint8_t *image = card_store_input(r->store);
      static const uint8_t png_magic[] = {137, 80, 78, 71, 13, 10, 26, 10};
      if (r->store->total >= 8 && !memcmp(image, png_magic, 8))
        r->avatar = true;
      else if (r->store->total >= 2 && image[0] == 255 && image[1] == 216)
        r->avatar = false;
      else {
        card_store_abort(r->store);
        notify(r, 2, CARD_FORMAT);
        changed(r);
        return;
      }
      r->store->avatar = r->avatar;
      r->decoding = true;
      r->job_session = r->session;
      notify(r, 2, CARD_ACK);
      changed(r);
      if (r->ops.start_decode)
        r->ops.start_decode(r->ops.user, r->avatar, r->job_session);
      else
        card_rx_image_done(r, CARD_DECODE, 0, 0);
      return;
    }
  }
  if (status != CARD_ACK) {
    r->receiving = false;
    card_store_abort(r->store);
  }
  notify(r, 2, status);
  if (op != 1 || status != CARD_ACK)
    changed(r);
}
void card_rx_feed(card_rx_t *r, const uint8_t *p, size_t n, uint32_t now) {
  if (!r || !r->connected)
    return;
  uint8_t type;
  const uint8_t *payload;
  uint16_t len;
  r->at = now;
  int state = card_frame_push(&r->frame, p, n, now, &type, &payload, &len);
  if (state < 0) {
    notify(r, 0, -state);
    return;
  }
  if (state == 1)
    dispatch(r, type, payload, len);
}
void card_rx_tick(card_rx_t *r, uint32_t now) {
  if (r->frame.have && (uint32_t)(now - r->frame.at) > 2000) {
    memset(&r->frame, 0, sizeof r->frame);
    notify(r, 0, CARD_TIMEOUT);
  }
  if (r->receiving && (uint32_t)(now - r->at) > 10000) {
    r->receiving = false;
    card_store_abort(r->store);
    notify(r, 2, CARD_TIMEOUT);
    changed(r);
  }
  if (r->score_receiving && (uint32_t)(now - r->at) > 10000) {
    r->score_receiving = false;
    r->score_total = r->score_written = 0;
    notify(r, CARD_TYPE_SCORE, CARD_TIMEOUT);
    changed(r);
  }
}
void card_rx_image_done(card_rx_t *r, int status, uint16_t w, uint16_t h) {
  if (!r->decoding)
    return;
  r->decoding = false;
  bool same = r->connected && r->session == r->job_session;
  if (!same) {
    card_store_abort(r->store);
    changed(r);
    return;
  }
  if (status == CARD_DONE)
    status = card_store_commit(r->store, w, h);
  if (status != CARD_DONE) {
    card_store_abort(r->store);
    if (same)
      notify(r, 2, status);
    changed(r);
    return;
  }
  if (r->avatar) {
    card_profile_t p = r->profile;
    memset(p.avatar, 0, sizeof p.avatar);
    memcpy(p.avatar, "custom", 6);
    if (strcmp(r->profile.avatar, "custom") &&
        (!r->ops.save_profile || !r->ops.save_profile(r->ops.user, &p)))
      status = CARD_STORAGE;
    else
      r->profile = p;
    if (same)
      notify(r, 2, status);
  } else if (same)
    r->pending_photo = r->store->banks[r->store->active].seq;
  changed(r);
}
void card_rx_presented(card_rx_t *r, uint32_t gen) {
  if (gen && gen == r->pending_photo) {
    r->pending_photo = 0;
    notify(r, 2, CARD_DONE);
    changed(r);
  }
}
