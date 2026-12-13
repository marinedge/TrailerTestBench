#pragma once

#include "udp_service.h"
#include <string>

std::string describeDecoded(const UdpService::DecodedMessage &decoded);
void logReceived(const UdpService::ReceivedFrame &frame, std::string_view details);
