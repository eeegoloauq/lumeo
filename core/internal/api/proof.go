package api

import (
	"crypto/hmac"
	"crypto/sha256"
	"encoding/hex"
)

// Pairing with a core that serves its own certificate, which no authority
// vouches for, binds the pairing code to that certificate instead. The device
// never sends the code over a connection it cannot verify: it sends
// deviceProof over the certificate it was shown, which the server checks
// against its own, so a certificate put in between fails and learns nothing
// it could pair with. The server answers with serverProof, which only a
// holder of the code makes, before the device pins the certificate. The code
// is 130 random bits, which leaves nothing to guess offline.
const (
	deviceRole = "lumeo pair device"
	serverRole = "lumeo pair server"
)

func DeviceProof(code string, certificate []byte) string {
	return pairProof(code, deviceRole, certificate)
}
func ServerProof(code string, certificate []byte) string {
	return pairProof(code, serverRole, certificate)
}
func proofHolds(want, got string) bool { return hmac.Equal([]byte(want), []byte(got)) }

func pairProof(code, role string, certificate []byte) string {
	sum := sha256.Sum256(certificate)
	mac := hmac.New(sha256.New, []byte(code))
	mac.Write([]byte(role))
	mac.Write([]byte{0})
	mac.Write(sum[:])
	return hex.EncodeToString(mac.Sum(nil))
}
