#!/usr/bin/env python3
"""Trains the chord symbols' glyph recognizer, data/glyphs.dat.

The glyphs come from tools/prepare_glyphs.cpp, prepared as the app prepares
pen strokes; the network is the one backend/handwriting/glyphs.h runs:

    build-pc/prepare_glyphs <emnist directory> /tmp/glyphs
    tools/train_glyphs.py /tmp/glyphs data/glyphs.dat [epochs]

The frets' digit recognizer, data/digits.dat, the same way:

    build-pc/prepare_glyphs --digits <emnist directory> /tmp/digits
    GLYPHS=digits tools/train_glyphs.py /tmp/digits data/digits.dat

Needs PyTorch and NumPy; it uses every core.
"""
import os
import struct
import sys
import time

import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F

CLASSES = ["A", "B", "C", "D", "E", "F", "G", "M",
           "a", "b", "d", "g", "i", "j", "l", "m", "o", "s", "t", "u",
           "1", "2", "3", "4", "5", "6", "7", "9",
           "#", "+", "/", "-",
           "^", "%"]
# GLYPHS=digits: the tablature's frets (prepare_glyphs --digits)
if os.environ.get("GLYPHS") == "digits":
    CLASSES = [str(d) for d in range(10)]


def load(path):
    with open(path, "rb") as f:
        assert f.read(9) == b"GLYPHSET1"
        (count,) = struct.unpack("<I", f.read(4))
        data = np.frombuffer(f.read(count * 785), dtype=np.uint8).reshape(count, 785)
    images = torch.from_numpy(data[:, 1:].reshape(count, 1, 28, 28).astype(np.float32) / 255)
    labels = torch.from_numpy(data[:, 0].astype(np.int64))
    return images, labels


class Net(nn.Module):
    def __init__(self):
        super().__init__()
        self.conv1 = nn.Conv2d(1, 32, 3, padding=1)
        self.conv2 = nn.Conv2d(32, 64, 3, padding=1)
        self.fc1 = nn.Linear(64 * 7 * 7, 128)
        self.fc2 = nn.Linear(128, len(CLASSES))

    def forward(self, x):
        x = F.max_pool2d(F.relu(self.conv1(x)), 2)
        x = F.max_pool2d(F.relu(self.conv2(x)), 2)
        x = F.relu(self.fc1(torch.flatten(x, 1)))
        return self.fc2(F.dropout(x, 0.3, self.training))


def augment(images):
    """Hands differ: small turns, slants, sizes, shifts, thicknesses."""
    n = images.shape[0]
    angle = (torch.rand(n) - 0.5) * 0.35
    shear = (torch.rand(n) - 0.5) * 0.5
    scale = 1 + (torch.rand(n) - 0.5) * 0.2
    shift = (torch.rand(n, 2) - 0.5) * 0.15
    cos, sin = torch.cos(angle) / scale, torch.sin(angle) / scale
    theta = torch.stack([torch.stack([cos, -sin + shear, shift[:, 0]], 1),
                         torch.stack([sin, cos, shift[:, 1]], 1)], 1)
    grid = F.affine_grid(theta, images.shape, align_corners=False)
    out = F.grid_sample(images, grid, align_corners=False)
    # Thicker strokes for some
    thick = torch.rand(n) < 0.3
    if thick.any():
        out[thick] = F.max_pool2d(out[thick], 3, 1, 1) * 0.8 + out[thick] * 0.2
    return out


def accuracy(net, images, labels):
    net.eval()
    with torch.no_grad():
        predicted = torch.cat([net(images[i:i + 4096]).argmax(1) for i in range(0, len(images), 4096)])
    return (predicted == labels).float().mean().item(), predicted


def save(net, path):
    with open(path, "wb") as f:
        f.write(b"GLYPHNET1")
        f.write(struct.pack("<I", len(CLASSES)))
        for layer in (net.conv1, net.conv2, net.fc1, net.fc2):
            f.write(layer.weight.detach().numpy().astype("<f4").tobytes())
            f.write(layer.bias.detach().numpy().astype("<f4").tobytes())


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    epochs = int(sys.argv[3]) if len(sys.argv) > 3 else 12
    torch.set_num_threads(torch.get_num_threads())
    train_images, train_labels = load(sys.argv[1] + "-train.bin")
    test_images, test_labels = load(sys.argv[1] + "-test.bin")
    print(f"{len(train_images)} training and {len(test_images)} test glyphs, {torch.get_num_threads()} threads")
    torch.manual_seed(1)
    net = Net()
    optimizer = torch.optim.Adam(net.parameters(), lr=2e-3)
    schedule = torch.optim.lr_scheduler.OneCycleLR(optimizer, 3e-3, total_steps=epochs * ((len(train_images) + 255) // 256))
    for epoch in range(epochs):
        start = time.time()
        net.train()
        order = torch.randperm(len(train_images))
        total = 0.0
        for i in range(0, len(order), 256):
            batch = order[i:i + 256]
            optimizer.zero_grad()
            loss = F.cross_entropy(net(augment(train_images[batch])), train_labels[batch])
            loss.backward()
            optimizer.step()
            schedule.step()
            total += loss.item() * len(batch)
        test, _ = accuracy(net, test_images, test_labels)
        print(f"epoch {epoch + 1}: loss {total / len(order):.3f}, test accuracy {test:.4f}, {time.time() - start:.0f} s", flush=True)
    save(net, sys.argv[2])
    test, predicted = accuracy(net, test_images, test_labels)
    print(f"Test accuracy: {test:.4f}")
    per_class = []
    for c, name in enumerate(CLASSES):
        mask = test_labels == c
        if mask.any():
            per_class.append(f"{name} {(predicted[mask] == c).float().mean().item() * 100:.0f}%")
    print("  ".join(per_class))


if __name__ == "__main__":
    main()
