; -*- coding: utf-8 -*-
;
; This source file is subject to the MIT License
; that is bundled with this package in the file LICENSE.txt.
; It is also available through the Internet at this address:
; https://opensource.org/license/mit
;
; @author   Sebastien LEGRAND
; @license  MIT License
;
; @brief    Code of the music cartridge for the audio test ROM (10): never runs,
;           a cartridge needs an RSCV chunk; audio.sys reads the ATRK asset

.text
.global main
main:
    j main
