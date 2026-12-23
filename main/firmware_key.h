#pragma once

/* The fingerprint of the key that signs new versions, from "espsecure digest-sbv2-public-key", in hex. It is public, and
 * the same as FIRMWARE_KEY_SHA256 of the server. Empty: this firmware refuses every update. */
#ifndef FIRMWARE_KEY_SHA256
#define FIRMWARE_KEY_SHA256 ""
#endif
