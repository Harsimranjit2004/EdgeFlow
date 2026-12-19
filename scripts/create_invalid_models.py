from pathlib import Path

models = Path("models")
original = (models / "tinycnn.pte").read_bytes()

(models / "empty.pte").write_bytes(b"")
(models / "invalid.pte").write_bytes(bytes([0xAB]) * 1024)
(models / "truncated.pte").write_bytes(original[:128])

corrupted = bytearray(original)
assert corrupted[4:8] == b"ET12", "Unexpected identifier location"
corrupted[4:8] = b"BAD!"
(models / "corrupted_identifier.pte").write_bytes(corrupted)

print("Invalid model fixtures created.")
