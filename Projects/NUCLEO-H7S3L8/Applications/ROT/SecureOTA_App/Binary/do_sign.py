import sys, os
sys.path.insert(0, r'C:\DizertatieFW\STM32CubeH7RS\Middlewares\Third_Party\mcuboot\scripts')
from imgtool import image
from imgtool.version import decode_version
from imgtool.keys import load as load_key

KEY = r'C:\DizertatieFW\STM32CubeH7RS\Projects\NUCLEO-H7S3L8\ROT_Provisioning\OEMiROT\Keys\OEMiROT_Authentication.pem'
INFILE = 'SecureOTA_App.bin'
OUTFILE = 'SecureOTA_App_signed.bin'

key = load_key(KEY)
print('Key type:', type(key).__name__)

img = image.Image(
    version=decode_version('1.2.0'),
    header_size=0x400,
    pad_header=True,
    pad=True,
    confirm=False,
    align=16,
    slot_size=0x20000,
    max_sectors=None,
    overwrite_only=True,
    endian='little',
    load_addr=None,
    rom_fixed=None,
    erased_val=None,
    save_enctlv=False,
    security_counter='auto',
    magic_val=0x96f3b83d,
    no_pad_tlv=False,
)

img.load(INFILE)
print('Payload size:', len(img.payload))

img.create(key, 'hash', None, dependencies=None, sw_type=None,
           custom_tlvs={}, clear=False, licence='0')
print('Image created')

img.save(OUTFILE, None)
print('Saved:', OUTFILE, 'size:', os.path.getsize(OUTFILE))
