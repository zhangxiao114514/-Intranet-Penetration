#pragma once
#include "pch.h"

namespace NAT {

class CryptoHelper {
public:
    enum class EncryptionMode {
        None,
        AES_128_CBC,
        AES_256_CBC,
        ChaCha20
    };
    
    CryptoHelper();
    ~CryptoHelper();
    
    bool Initialize(EncryptionMode mode = EncryptionMode::AES_256_CBC);
    
    bool GenerateKey(const std::string& password, std::vector<uint8_t>& key);
    bool GenerateIV(std::vector<uint8_t>& iv);
    
    bool Encrypt(const uint8_t* plaintext, size_t plaintextSize,
                 const uint8_t* key, const uint8_t* iv,
                 std::vector<uint8_t>& ciphertext);
    
    bool Decrypt(const uint8_t* ciphertext, size_t ciphertextSize,
                 const uint8_t* key, const uint8_t* iv,
                 std::vector<uint8_t>& plaintext);
    
    bool GenerateRandomBytes(uint8_t* buffer, size_t size);
    
    std::string ComputeSHA256(const std::string& input);
    std::string ComputeMD5(const std::string& input);
    
    static std::string BytesToHex(const uint8_t* bytes, size_t size);
    static bool HexToBytes(const std::string& hex, std::vector<uint8_t>& bytes);
    
    static std::string Base64Encode(const uint8_t* data, size_t size);
    static bool Base64Decode(const std::string& base64, std::vector<uint8_t>& data);
    
private:
    EncryptionMode m_mode;
    bool m_initialized;
    
    bool PKCS7Pad(std::vector<uint8_t>& data, size_t blockSize);
    bool PKCS7Unpad(std::vector<uint8_t>& data);
    
    bool XORCipher(const uint8_t* input, size_t size, const uint8_t* key, size_t keySize,
                   uint8_t* output);
};

} // namespace NAT