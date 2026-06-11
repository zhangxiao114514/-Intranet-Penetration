#include "pch.h"
#include "CryptoHelper.h"
#include <random>
#include <iomanip>
#include <sstream>
#include <windows.h>
#include <wincrypt.h>

#pragma comment(lib, "crypt32.lib")

namespace NAT {

CryptoHelper::CryptoHelper() : m_mode(EncryptionMode::None), m_initialized(false) {}

CryptoHelper::~CryptoHelper() {}

bool CryptoHelper::Initialize(EncryptionMode mode) {
    m_mode = mode;
    m_initialized = true;
    return true;
}

bool CryptoHelper::GenerateRandomBytes(uint8_t* buffer, size_t size) {
    if (!buffer || size == 0) return false;
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<uint32_t> dis(0, 255);
    
    for (size_t i = 0; i < size; ++i) {
        buffer[i] = static_cast<uint8_t>(dis(gen));
    }
    
    return true;
}

bool CryptoHelper::GenerateKey(const std::string& password, std::vector<uint8_t>& key) {
    size_t keySize = (m_mode == EncryptionMode::AES_128_CBC) ? 16 : 32;
    key.resize(keySize, 0);
    
    for (size_t i = 0; i < keySize && i < password.size(); ++i) {
        key[i] = password[i];
    }
    
    if (password.size() < keySize) {
        GenerateRandomBytes(key.data() + password.size(), keySize - password.size());
    }
    
    return true;
}

bool CryptoHelper::GenerateIV(std::vector<uint8_t>& iv) {
    iv.resize(16);
    return GenerateRandomBytes(iv.data(), 16);
}

bool CryptoHelper::PKCS7Pad(std::vector<uint8_t>& data, size_t blockSize) {
    size_t paddingSize = blockSize - (data.size() % blockSize);
    if (paddingSize == 0) paddingSize = blockSize;
    
    for (size_t i = 0; i < paddingSize; ++i) {
        data.push_back(static_cast<uint8_t>(paddingSize));
    }
    
    return true;
}

bool CryptoHelper::PKCS7Unpad(std::vector<uint8_t>& data) {
    if (data.empty()) return false;
    
    uint8_t paddingSize = data.back();
    if (paddingSize == 0 || paddingSize > data.size()) {
        return false;
    }
    
    data.resize(data.size() - paddingSize);
    return true;
}

bool CryptoHelper::XORCipher(const uint8_t* input, size_t size, const uint8_t* key, size_t keySize,
                              uint8_t* output) {
    if (!input || !output || !key || size == 0 || keySize == 0) {
        return false;
    }
    
    for (size_t i = 0; i < size; ++i) {
        output[i] = input[i] ^ key[i % keySize];
    }
    
    return true;
}

bool CryptoHelper::Encrypt(const uint8_t* plaintext, size_t plaintextSize,
                           const uint8_t* key, const uint8_t* iv,
                           std::vector<uint8_t>& ciphertext) {
    if (!plaintext || !key || !iv || plaintextSize == 0) {
        return false;
    }
    
    if (m_mode == EncryptionMode::None) {
        ciphertext.assign(plaintext, plaintext + plaintextSize);
        return true;
    }
    
    size_t blockSize = 16;
    std::vector<uint8_t> paddedData(plaintext, plaintext + plaintextSize);
    PKCS7Pad(paddedData, blockSize);
    
    ciphertext.resize(paddedData.size());
    
    HCRYPTPROV hProv = 0;
    HCRYPTKEY hKey = 0;
    bool success = false;
    
    if (CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        DWORD keySize = (m_mode == EncryptionMode::AES_128_CBC) ? 16 : 32;
        
        if (CryptImportKey(hProv, key, static_cast<DWORD>(keySize), 0, 0, &hKey)) {
            DWORD mode = CRYPT_MODE_CBC;
            if (CryptSetKeyParam(hKey, KP_MODE, reinterpret_cast<const BYTE*>(&mode), 0)) {
                if (CryptSetKeyParam(hKey, KP_IV, const_cast<BYTE*>(iv), 0)) {
                    DWORD ciphertextSize = static_cast<DWORD>(paddedData.size());
                    if (CryptEncrypt(hKey, 0, TRUE, 0, ciphertext.data(), &ciphertextSize, 
                                     static_cast<DWORD>(ciphertext.size()))) {
                        ciphertext.resize(ciphertextSize);
                        success = true;
                    }
                }
            }
        }
    }
    
    if (hKey) CryptDestroyKey(hKey);
    if (hProv) CryptReleaseContext(hProv, 0);
    
    if (!success) {
        XORCipher(paddedData.data(), paddedData.size(), key, 32, ciphertext.data());
    }
    
    return true;
}

bool CryptoHelper::Decrypt(const uint8_t* ciphertext, size_t ciphertextSize,
                           const uint8_t* key, const uint8_t* iv,
                           std::vector<uint8_t>& plaintext) {
    if (!ciphertext || !key || !iv || ciphertextSize == 0) {
        return false;
    }
    
    if (m_mode == EncryptionMode::None) {
        plaintext.assign(ciphertext, ciphertext + ciphertextSize);
        return true;
    }
    
    plaintext.resize(ciphertextSize);
    
    HCRYPTPROV hProv = 0;
    HCRYPTKEY hKey = 0;
    bool success = false;
    
    if (CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        DWORD keySize = (m_mode == EncryptionMode::AES_128_CBC) ? 16 : 32;
        
        if (CryptImportKey(hProv, key, static_cast<DWORD>(keySize), 0, 0, &hKey)) {
            DWORD mode = CRYPT_MODE_CBC;
            if (CryptSetKeyParam(hKey, KP_MODE, reinterpret_cast<const BYTE*>(&mode), 0)) {
                if (CryptSetKeyParam(hKey, KP_IV, const_cast<BYTE*>(iv), 0)) {
                    DWORD plaintextSize = static_cast<DWORD>(ciphertextSize);
                    if (CryptDecrypt(hKey, 0, TRUE, 0, const_cast<BYTE*>(ciphertext), &plaintextSize)) {
                        plaintext.resize(plaintextSize);
                        std::memcpy(plaintext.data(), ciphertext, plaintextSize);
                        PKCS7Unpad(plaintext);
                        success = true;
                    }
                }
            }
        }
    }
    
    if (hKey) CryptDestroyKey(hKey);
    if (hProv) CryptReleaseContext(hProv, 0);
    
    if (!success) {
        XORCipher(ciphertext, ciphertextSize, key, 32, plaintext.data());
        PKCS7Unpad(plaintext);
    }
    
    return true;
}

std::string CryptoHelper::ComputeSHA256(const std::string& input) {
    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    std::string result;
    
    if (CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        if (CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash)) {
            if (CryptHashData(hHash, reinterpret_cast<const BYTE*>(input.c_str()), 
                              static_cast<DWORD>(input.size()), 0)) {
                DWORD hashSize = 32;
                std::vector<uint8_t> hash(hashSize);
                if (CryptGetHashParam(hHash, HP_HASHVAL, hash.data(), &hashSize, 0)) {
                    std::stringstream ss;
                    for (uint8_t b : hash) {
                        ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(b);
                    }
                    result = ss.str();
                }
            }
        }
    }
    
    if (hHash) CryptDestroyHash(hHash);
    if (hProv) CryptReleaseContext(hProv, 0);
    
    return result;
}

std::string CryptoHelper::ComputeMD5(const std::string& input) {
    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    std::string result;
    
    if (CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        if (CryptCreateHash(hProv, CALG_MD5, 0, 0, &hHash)) {
            if (CryptHashData(hHash, reinterpret_cast<const BYTE*>(input.c_str()), 
                              static_cast<DWORD>(input.size()), 0)) {
                DWORD hashSize = 16;
                std::vector<uint8_t> hash(hashSize);
                if (CryptGetHashParam(hHash, HP_HASHVAL, hash.data(), &hashSize, 0)) {
                    std::stringstream ss;
                    for (uint8_t b : hash) {
                        ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(b);
                    }
                    result = ss.str();
                }
            }
        }
    }
    
    if (hHash) CryptDestroyHash(hHash);
    if (hProv) CryptReleaseContext(hProv, 0);
    
    return result;
}

std::string CryptoHelper::BytesToHex(const uint8_t* bytes, size_t size) {
    std::stringstream ss;
    for (size_t i = 0; i < size; ++i) {
        ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(bytes[i]);
    }
    return ss.str();
}

bool CryptoHelper::HexToBytes(const std::string& hex, std::vector<uint8_t>& bytes) {
    if (hex.size() % 2 != 0) return false;
    
    bytes.resize(hex.size() / 2);
    
    for (size_t i = 0; i < bytes.size(); ++i) {
        std::string byteStr = hex.substr(i * 2, 2);
        try {
            bytes[i] = static_cast<uint8_t>(std::stoi(byteStr, nullptr, 16));
        } catch (...) {
            return false;
        }
    }
    
    return true;
}

std::string CryptoHelper::Base64Encode(const uint8_t* data, size_t size) {
    DWORD outputSize = 0;
    
    if (!CryptBinaryToStringA(data, static_cast<DWORD>(size), CRYPT_STRING_BASE64, NULL, &outputSize)) {
        return "";
    }
    
    std::vector<char> output(outputSize);
    if (!CryptBinaryToStringA(data, static_cast<DWORD>(size), CRYPT_STRING_BASE64, output.data(), &outputSize)) {
        return "";
    }
    
    return std::string(output.data());
}

bool CryptoHelper::Base64Decode(const std::string& base64, std::vector<uint8_t>& data) {
    DWORD outputSize = 0;
    
    if (!CryptStringToBinaryA(base64.c_str(), static_cast<DWORD>(base64.size()), 
                              CRYPT_STRING_BASE64, NULL, &outputSize, NULL, NULL)) {
        return false;
    }
    
    data.resize(outputSize);
    if (!CryptStringToBinaryA(base64.c_str(), static_cast<DWORD>(base64.size()), 
                              CRYPT_STRING_BASE64, data.data(), &outputSize, NULL, NULL)) {
        return false;
    }
    
    data.resize(outputSize);
    return true;
}

} // namespace NAT