"""Keep native datagram bytes while avoiding redundant plaintext copies/growth."""


def adapt_codec(text):
    before = '''    std::vector<u8> packet{Marker,
                           static_cast<u8>(FlagValid | kind | (communication_id ? FlagDigest : 0)),
                           static_cast<u8>(src_vport >> 8),
                           static_cast<u8>(src_vport),
                           static_cast<u8>(dst_vport >> 8),
                           static_cast<u8>(dst_vport)};
    if (communication_id) {
        packet.insert(packet.end(), communication_id->begin(), communication_id->end());
    }
    packet.insert(packet.end(), body.begin(), body.end());
    return packet;'''
    after = '''    std::vector<u8> packet;
    const size_t prefix = 6 + (communication_id ? communication_id->size() : 0);
    if (body.size() > packet.max_size() - prefix) {
        throw std::length_error("P2P datagram too large");
    }
    packet.resize(prefix + body.size());
    packet[0] = Marker;
    packet[1] = static_cast<u8>(FlagValid | kind | (communication_id ? FlagDigest : 0));
    packet[2] = static_cast<u8>(src_vport >> 8);
    packet[3] = static_cast<u8>(src_vport);
    packet[4] = static_cast<u8>(dst_vport >> 8);
    packet[5] = static_cast<u8>(dst_vport);
    if (communication_id) {
        std::copy(communication_id->begin(), communication_id->end(), packet.begin() + 6);
    }
    std::copy(body.begin(), body.end(), packet.begin() + prefix);
    return packet;'''
    assert text.count(before) == 1, 'Pinned native datagram frame changed'
    text = text.replace(before, after)
    before = '''                                             Protection protection) {
    u8 mode = 0;
    const auto body = Protect(payload, to, protection, mode);'''
    after = '''                                             Protection protection) {
    if (!protection.crypto && !protection.signature) {
        return FrameDatagram(src_vport, dst_vport, KindDatagram,
                             keyring->GetCommunicationId(), payload);
    }
    u8 mode = 0;
    const auto body = Protect(payload, to, protection, mode);'''
    assert text.count(before) == 1, 'Pinned native UDP protection entry changed'
    text = text.replace(before, after)
    return '#include <algorithm>\n#include <stdexcept>\n' + text
