miniz_tinfl.c, miniz_tinfl.h and miniz_common.h are from upstream
https://github.com/richgel999/miniz/tree/293d4db1b7d0ffee9756d035b9ac6f7431ef8492
(tag 3.0.2) under the MIT license reproduced in miniz_tinfl.c. The small
miniz.h and miniz_export.h files here are project-local configuration.
Only the streaming low-level decoder is used. Raw DEFLATE is wrapped in
our own bounded ZIP reader which checks declared size and CRC.
